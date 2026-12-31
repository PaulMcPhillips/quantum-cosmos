"""Download the public data that the simulator uses, and convert it to small files.

Only the Python standard library is necessary. Run it from the project folder:
    python tools/fetch_data.py            (all data)
    python tools/fetch_data.py planets    (one part: planets moons small stars atoms textures maps tectonics
                                           molecules worm)

The part "maps" downloads 1.6 GB and needs the program "maptool". Thus build the project first.

Sources
    JPL Horizons         positions and velocities of the Sun, planets and moons (DE441)
    JPL SBDB             orbits of asteroids and comets
    HYG database v4.1    positions, colours and velocities of 100 000+ stars (CC BY-SA 4.0)
    PubChem              periodic table
    IAEA AME2020         measured masses of all known nuclei
    Solar System Scope   planet textures, and the small photo of the clouds (CC BY 4.0)
    NASA PDS             heights of the Moon (LRO LOLA) and Mars (MGS MOLA) (public domain)
    USGS Astrogeology    heights of Mercury and Venus, maps of the large moons (public domain)
    NOAA ETOPO1          heights of the Earth and its sea floor (public domain)
    Mueller et al. 2022  plate shapes and plate motion of the last 1000 million years (CC BY 4.0),
                         from the GPlates server; the GPlates Web Service gives the plate borders
    Bird 2003 (PB2002)   plates, borders and speeds of today (digital version of H. Ahlenius, ODC-By)
    USGS                 earthquakes since 1900 with a magnitude of 6.5 or more (public domain)
    NOAA NCEI            volcanoes that were active in the last 12 000 years (public domain)
    Protein Data Bank    places of all atoms in 29 proteins, DNA, RNA and a virus (CC0)
    Moyle et al. 2021    places of all cells of a worm embryo for each minute (Zenodo 6460375, CC BY 4.0)
    WormBase             names and types of all cells of the worm C. elegans (CC BY 4.0)
    NASA/JPL/SSI/LPI     maps of the moons of Saturn, Triton, Pluto and Charon (public domain)
"""
import concurrent.futures, contextlib, csv, gzip, io, json, math, os, re, shutil, struct, subprocess, sys, tempfile, time
import urllib.error, urllib.parse, urllib.request, zipfile, zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA = os.path.join(ROOT, "data")
RAW = os.path.join(DATA, "raw")
TEX = os.path.join(ROOT, "assets", "textures")
EPOCH = 2460676.5  # Julian date of 2025-01-01 00:00 TDB. All start states use this time.


def get(url, tries=4):
    """Return the bytes at a URL. Wait and try again if the server is busy."""
    for k in range(tries):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "QuantumCosmos-fetch/1.0"})
            return urllib.request.urlopen(req, timeout=90).read()
        except Exception as err:
            if k == tries - 1:
                raise RuntimeError(f"{url}: {err}")
            time.sleep(3 * (k + 1))


@contextlib.contextmanager
def new_file(name, binary=False):
    """Open a file of the data folder for writing.

    The new content goes to a file with the end ".part" first. It replaces the old file only when it is complete.
    Thus the old file stays as it is if a download fails.
    """
    path = os.path.join(DATA, name)
    part = path + ".part"
    try:
        with open(part, "wb") if binary else open(part, "w", newline="", encoding="utf-8") as f:
            yield f
        os.replace(part, path)
    finally:
        if os.path.exists(part):
            os.remove(part)


def horizons(target, centre, dates):
    """Return [(jd, x, y, z, vx, vy, vz)] in km and km/s, ecliptic J2000 axes."""
    q = {
        "format": "text", "COMMAND": f"'{target}'", "OBJ_DATA": "'NO'",
        "EPHEM_TYPE": "'VECTORS'", "CENTER": f"'{centre}'",
        "TLIST": "'" + "\n".join(f"{d:.6f}" for d in dates) + "'", "TLIST_TYPE": "'JD'",
        "VEC_TABLE": "'2'", "OUT_UNITS": "'KM-S'", "CSV_FORMAT": "'YES'",
        "REF_PLANE": "'ECLIPTIC'",
    }
    text = get("https://ssd.jpl.nasa.gov/api/horizons.api?" + urllib.parse.urlencode(q)).decode()
    if "$$SOE" not in text:
        raise RuntimeError(f"Horizons gave no data for {target}: {text[-400:]}")
    rows = []
    for line in text.split("$$SOE")[1].split("$$EOE")[0].strip().splitlines():
        c = line.split(",")
        rows.append((float(c[0]), *[float(v) for v in c[2:8]]))
    return rows


# name, Horizons id, GM in km^3/s^2 (DE440). The outer planets use the barycentre of
# the planet and its moons, because the moons are not separate bodies in the N-body step.
PLANETS = [
    ("Sun", "10", 132712440041.93938), ("Mercury", "199", 22031.868551),
    ("Venus", "299", 324858.592), ("Earth", "399", 398600.435507),
    ("Moon", "301", 4902.800118), ("Mars", "4", 42828.375816),
    ("Jupiter", "5", 126712764.1), ("Saturn", "6", 37940584.8418),
    ("Uranus", "7", 5794556.4), ("Neptune", "8", 6836527.10058),
    ("Pluto", "9", 975.5), ("Ceres", "1;", 62.62890),
    ("Pallas", "2;", 13.665878), ("Vesta", "4;", 17.288245),
    ("Apophis", "99942;", 4.07e-9),  # 340 m wide. It passes the Earth on 13 April 2029.
]
# Extra dates. The unit tests compare the simulation with JPL at these dates.
CHECK = [2433282.5, 2444239.5, 2451545.0, 2458849.5, 2462502.5, 2469807.5, 2488069.5]
# Each near miss of a planet makes a small error in the orbit of Apophis much larger. Thus its dates are
# between two near misses.
CHECK_APOPHIS = [2461041.5, 2461771.5, 2462137.5]


def planets():
    with new_file("planets.csv") as f, new_file("planets_check.csv") as g:
        w, c = csv.writer(f), csv.writer(g)
        w.writerow("name gm x y z vx vy vz".split())
        c.writerow("name jd x y z".split())
        for name, ident, gm in PLANETS:
            check = CHECK_APOPHIS if name == "Apophis" else CHECK
            for r in horizons(ident, "500@0", sorted(check + [EPOCH])):
                if r[0] == EPOCH:
                    w.writerow([name, gm, *r[1:]])
                else:
                    c.writerow([name, *r[:4]])
            print("planet", name, flush=True)


# name, Horizons id, parent name, parent centre, GM, mean radius (km), approximate period (days)
MOONS = [
    ("Phobos", 401, "Mars", 499, 7.087e-4, 11.08, 0.3189), ("Deimos", 402, "Mars", 499, 9.62e-5, 6.2, 1.2624),
    ("Io", 501, "Jupiter", 599, 5959.916, 1821.5, 1.7691), ("Europa", 502, "Jupiter", 599, 3202.739, 1560.8, 3.5512),
    ("Ganymede", 503, "Jupiter", 599, 9887.834, 2631.2, 7.1546), ("Callisto", 504, "Jupiter", 599, 7179.289, 2410.3, 16.689),
    ("Mimas", 601, "Saturn", 699, 2.5035, 198.2, 0.9424), ("Enceladus", 602, "Saturn", 699, 7.2112, 252.1, 1.3702),
    ("Tethys", 603, "Saturn", 699, 41.21, 531.1, 1.8878), ("Dione", 604, "Saturn", 699, 73.116, 561.4, 2.7369),
    ("Rhea", 605, "Saturn", 699, 153.94, 763.8, 4.5182), ("Titan", 606, "Saturn", 699, 8978.138, 2574.7, 15.945),
    ("Iapetus", 608, "Saturn", 699, 120.51, 734.5, 79.32),
    ("Ariel", 701, "Uranus", 799, 83.46, 578.9, 2.5204), ("Umbriel", 702, "Uranus", 799, 85.09, 584.7, 4.1442),
    ("Titania", 703, "Uranus", 799, 226.9, 788.9, 8.7059), ("Oberon", 704, "Uranus", 799, 205.3, 761.4, 13.463),
    ("Miranda", 705, "Uranus", 799, 4.3, 235.8, 1.4135),
    ("Triton", 801, "Neptune", 899, 1428.495, 1352.6, 5.8769), ("Charon", 901, "Pluto", 999, 106.1, 606.0, 6.3872),
]


def cross(a, b):
    return (a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0])


def dot(a, b):
    return sum(p*q for p, q in zip(a, b))


def unit(a):
    n = math.sqrt(dot(a, a))
    return tuple(v/n for v in a)


def moons():
    """Get each moon and find its mean orbital rate.

    An instantaneous (osculating) orbit gives a small error in the rate, and that error
    grows with time. So compare the orbital angle at longer and longer times, and correct
    the rate at each step.
    """
    with new_file("moons.csv") as f:
        w = csv.writer(f)
        w.writerow("name parent gm radius x y z vx vy vz n cx cy cz cjd".split())
        for name, ident, parent, centre, gm, radius, period in MOONS:
            dates, t = [EPOCH], period
            while t < 9000:
                dates.append(round(EPOCH + t, 6))
                t *= 4
            dates.append(EPOCH + 9131.0)  # The last date is also the check date.
            rows = horizons(ident, f"500@{centre}", dates)
            r0, v0 = rows[0][1:4], rows[0][4:7]
            p = unit(r0)
            q = cross(unit(cross(r0, v0)), p)
            n = 2*math.pi/period  # rad per day, first estimate
            for r in rows[1:]:
                dt = r[0] - EPOCH
                angle = math.atan2(dot(r[1:4], q), dot(r[1:4], p))
                expect = n*dt
                n += ((angle - expect + math.pi) % (2*math.pi) - math.pi)/dt
            last = rows[-1]
            w.writerow([name, parent, gm, radius, *r0, *v0, repr(n/86400), *last[1:4], last[0]])
            print("moon", name, "period", round(2*math.pi/n, 6), "days", flush=True)


# The planets change the orbit of a comet between two passages near the Sun. For these comets, JPL Horizons gives
# the orbit at each passage: start of the name, command for Horizons, dates (JD).
PASSAGES = {
    "1P/": ("DES=1P;CAP;NOFRAG", [2391598.5, 2418781.5, 2446471.0, 2474034.0, 2500573.5]),  # Halley, 1835 to 2134
    "C/1995 O1": ("DES=C/1995 O1;", [2450539.5]),  # Hale-Bopp, 1997
}


def orbit_at(target, dates):
    """Return [epoch, e, q, i, node, peri, tp] of a comet for each date. Units: au, degrees, JD."""
    q = {"format": "text", "COMMAND": f"'{target}'", "OBJ_DATA": "'NO'", "EPHEM_TYPE": "'ELEMENTS'",
         "CENTER": "'500@10'", "REF_PLANE": "'ECLIPTIC'", "OUT_UNITS": "'AU-D'", "CSV_FORMAT": "'YES'",
         "TLIST": " ".join(f"'{d}'" for d in dates)}
    text = get("https://ssd.jpl.nasa.gov/api/horizons.api?" + urllib.parse.urlencode(q)).decode()
    if "$$SOE" not in text:
        raise RuntimeError(f"Horizons gave no orbit for {target}: {text[-400:]}")
    table = [line.split(",") for line in text.split("$$SOE")[1].split("$$EOE")[0].strip().splitlines()]
    return [[f"{float(c[0]):.1f}"] + [f"{float(v):.12g}" for v in c[2:7]] + [f"{float(c[7]):.6f}"] for c in table]


def small():
    """Asteroids (H < 13) and comets. Angles in degrees, distances in au, times in JD."""
    base = "https://ssd-api.jpl.nasa.gov/sbdb_query.api?full-prec=true&"
    q = {"fields": "full_name,epoch,e,a,i,om,w,ma,H,class", "sb-kind": "a",
         "sb-cdata": json.dumps({"AND": ["H|LT|13"]})}
    rows = json.loads(get(base + urllib.parse.urlencode(q)))["data"]
    with new_file("asteroids.csv") as f:
        w = csv.writer(f)
        w.writerow("name epoch e a i om w ma H class".split())
        for r in rows:
            if all(r[1:8]):
                w.writerow([r[0].strip()] + [f"{float(v):.9g}" if k else f"{float(v):.1f}" for k, v in enumerate(r[1:9])] + [r[9]])
    print("asteroids", len(rows), flush=True)
    q = {"fields": "full_name,epoch,e,q,i,om,w,tp,M1,K1", "sb-kind": "c"}
    rows = json.loads(get(base + urllib.parse.urlencode(q)))["data"]
    famous = ("1P/", "2P/", "9P/", "12P/", "19P/", "46P/", "55P/", "67P/", "81P/", "103P/", "109P/", "153P/", "C/1995 O1", "C/1996 B2",
              "C/2006 P1", "C/2011 L4", "C/2020 F3", "C/2023 A3", "C/2024 G3", "C/1965 S1-A", "C/1577 V1", "C/1680 V1", "2I/", "3I/")
    keep = [r for r in rows if r[0].strip().startswith(famous) and all(r[1:8])]
    with new_file("comets.csv") as f:
        w = csv.writer(f)
        w.writerow("name epoch e q i om w tp M1 K1".split())
        for r in keep:
            name = r[0].strip()
            orbits = [r[1:8]]
            for start, (target, dates) in PASSAGES.items():
                if name.startswith(start):
                    orbits = orbit_at(target, dates)
            for orbit in orbits:  # more than one line for a comet with more than one passage
                w.writerow([name, *orbit, r[8] or 8, r[9] or 10])
    print("comets", len(keep), flush=True)


def stars():
    """Write stars.bin (8 floats for each star) and star_names.csv."""
    text = get("https://raw.githubusercontent.com/astronexus/HYG-Database/main/hyg/CURRENT/hygdata_v41.csv").decode()
    count = 0
    with new_file("stars.bin", binary=True) as f, new_file("star_names.csv") as g:
        w = csv.writer(g)
        w.writerow("index name spectrum".split())
        for r in csv.DictReader(text.splitlines()):
            if r["id"] == "0" or float(r["dist"]) >= 100000:  # 100000 means "not known"
                continue
            ci = float(r["ci"]) if r["ci"] else 0.6
            f.write(struct.pack("<8f", *(float(r[k]) for k in ("x", "y", "z", "vx", "vy", "vz", "absmag")), ci))
            if r["proper"]:
                w.writerow([count, r["proper"], r["spect"]])
            count += 1
    print("stars", count, flush=True)


def atoms():
    with new_file("elements.csv", binary=True) as f:
        f.write(get("https://pubchem.ncbi.nlm.nih.gov/rest/pug/periodictable/CSV"))
    text = get("https://www-nds.iaea.org/amdc/ame2020/mass_1.mas20.txt").decode()
    with new_file("nuclides.csv") as f:
        w = csv.writer(f)
        w.writerow("z n symbol mass_excess_kev binding_per_a_kev measured".split())
        n = 0
        for line in text.splitlines():
            try:  # Fixed-width columns. '#' marks a value that is an estimate.
                nn, z = int(line[4:9]), int(line[9:14])
                excess, bind = line[28:42].strip(), line[54:67].strip()
                w.writerow([z, nn, line[20:23].strip(), float(excess.replace("#", "")),
                            float(bind.replace("#", "")), 0 if "#" in excess else 1])
                n += 1
            except ValueError:
                continue
    print("nuclides", n, flush=True)


TEXTURES = ["8k_sun", "8k_mercury", "4k_venus_atmosphere", "8k_earth_daymap", "8k_earth_nightmap", "8k_earth_clouds",
            "8k_moon", "8k_mars", "8k_jupiter", "8k_saturn", "2k_uranus", "2k_neptune", "4k_ceres_fictional", "8k_saturn_ring_alpha",
            "8k_venus_surface"]


def textures():
    def one(name):
        ext = ".png" if "ring" in name else ".jpg"
        path = os.path.join(TEX, name + ext)
        if not os.path.exists(path):
            data = get("https://www.solarsystemscope.com/textures/download/" + name + ext)
            if data[:2] != b"\xff\xd8" and data[:4] != b"\x89PNG":
                raise RuntimeError(name + " is not an image")
            with open(path + ".part", "wb") as f:
                f.write(data)
            os.replace(path + ".part", path)  # An interrupted download cannot leave a bad file.
            time.sleep(1)  # Do not overload the server.
        print("texture", name, flush=True)
    for name in TEXTURES:
        one(name)


PDS = "https://pds-geosciences.wustl.edu/"
USGS = "https://planetarymaps.usgs.gov/mosaic/"
JPL = "https://d2pn8kiwq2w21t.cloudfront.net/original_images/jpegPIA"
ETOPO = ("https://coastwatch.pfeg.noaa.gov/erddap/griddap/etopo180.nc?altitude"
         "%5B(-90.0):4:(90.0)%5D%5B(-180.0):4:(180.0)%5D")
# file, width, address, options for maptool (see the start of tools/maptool.cpp)
MAPS = [
    ("h_moon.png", 5760, PDS + "lro/lro-l-lola-3-rdr-v1/lrolol_1xxx/data/lola_gdr/cylindrical/img/ldem_16.img", "le .5"),
    ("h_mars.png", 5760, PDS + "mgs/mgs-m-mola-5-megdr-l3-v1/mgsl_300x/meg016/megt90n000eb.img", "be 1"),
    ("h_venus.png", 4096, USGS + "Venus_Magellan_Topography_Global_4641m_v02.tif", "tif 1"),
    ("h_mercury.png", 5760, USGS + "Mercury_Messenger_USGS_DEM_Global_665m_v2.tif", "tif .5"),
    ("h_earth.png", 5400, ETOPO, "nc 1"),
    ("m_io.jpg", 4096, USGS + "Io_GalileoSSI-Voyager_Global_Mosaic_ClrMerge_1km.tif", "sat=.8 gain=1.25"),
    ("m_europa.jpg", 4096, USGS + "Europa_Voyager_GalileoSSI_global_mosaic_500m.tif",
     "shift=.5 fill=1 gain=1.12 gamma=1.25 ramp=.34,.22,.14,.82,.75,.67,.97,.97,.96"),
    ("m_ganymede.jpg", 4096, USGS + "Ganymede_Voyager_GalileoSSI_Global_ClrMosaic_1435m.tif",
     "shift=.5 fill=1 sat=.75 gain=1.2"),
    ("m_callisto.jpg", 4096, USGS + "Callisto_Voyager_GalileoSSI_global_mosaic_1km.tif",
     "shift=.5 fill=1 gain=1.7 gamma=.9 ramp=.10,.08,.06,.46,.40,.33,.95,.92,.86"),
    ("m_titan.jpg", 2048, USGS + "Titan_ISS_P19658_Mosaic_Global_4km.tif", "shift=.5 fill=1 ramp=.30,.18,.08,.95,.70,.35"),
    ("m_phobos.jpg", 4096, USGS + "Phobos_Viking_Mosaic_40ppd_DLRcontrol.tif", "ramp=.08,.07,.06,.72,.66,.60"),
    ("m_mimas.jpg", 4096, JPL + "18437.jpg", "shift=.5 sat=.12"),
    ("m_enceladus.jpg", 4096, JPL + "18435.jpg", "shift=.5 sat=.35 gain=1.35"),
    ("m_tethys.jpg", 4096, JPL + "18439.jpg", "shift=.5 sat=.12 gain=1.2"),
    ("m_dione.jpg", 4096, JPL + "18434.jpg", "shift=.5 sat=.12 gain=1.15"),
    ("m_rhea.jpg", 4096, JPL + "18438.jpg", "shift=.5 sat=.12 gain=1.15"),
    ("m_iapetus.jpg", 4096, JPL + "18436.jpg", "shift=.5 sat=.5 gain=1.1"),
    ("m_triton.jpg", 4096, JPL + "18668.jpg", "fill=1 ramp=.26,.21,.19,.70,.61,.57,.96,.93,.91"),
    ("m_pluto.jpg", 4096, JPL + "19858.jpg", "shift=.5 fill=1 ramp=.26,.16,.11,.64,.51,.40,.88,.79,.68,.97,.94,.89"),
    ("m_charon.jpg", 4096, JPL + "19866.jpg", "fill=1 ramp=.20,.16,.14,.60,.57,.55,.88,.87,.86"),
]


def maps():
    """Get the original maps of NASA, USGS and NOAA, and convert them with maptool."""
    folders = [os.path.join(ROOT, "build"), os.path.join(tempfile.gettempdir(), "QuantumCosmos-build")]
    tool = os.environ.get("MAPTOOL") or shutil.which("maptool", path=os.pathsep.join(folders))
    if not tool:
        raise SystemExit("maptool is not available. Build the project first (build.ps1).")

    def one(entry):
        name, width, url, options = entry
        path = os.path.join(TEX, name)
        if os.path.exists(path):
            return
        raw = os.path.join(RAW, name + ".original")
        data = get(url)
        with open(raw, "wb") as f:
            f.write(data)
        opt = options.split()
        size = [str(width), str(width // 2)]
        part = path[:-4] + ".part" + path[-4:]  # An interrupted run cannot leave a bad file.
        if name.startswith("h_"):
            command = [tool, "height", part, *size, opt[0], raw, opt[1]]
            if name == "h_earth.png":  # a small copy with 0.5 degree for the plate tectonics model
                small = os.path.join(DATA, "earth_height.part.bin")
                subprocess.run([*command[:2], small, "720", "360", *command[5:]], check=True, stdout=subprocess.DEVNULL)
                os.replace(small, os.path.join(DATA, "earth_height.bin"))
        else:
            command = [tool, "colour", part, *size, raw, *opt]
        subprocess.run(command, check=True, stdout=subprocess.DEVNULL)
        os.replace(part, path)
        os.remove(raw)  # The original files are large, and the game does not need them.
        print("map", name, flush=True)

    os.makedirs(RAW, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        list(pool.map(one, MAPS))

    # A small copy of the cloud photo. The weather takes the shapes of its clouds from it when the map pack is not there.
    photo, small = os.path.join(TEX, "8k_earth_clouds.jpg"), os.path.join(DATA, "earth_clouds.jpg")
    if os.path.exists(photo) and not os.path.exists(small):
        part = os.path.join(DATA, "earth_clouds.part.jpg")
        subprocess.run([tool, "grey", part, "4096", "2048", photo, "75"], check=True, stdout=subprocess.DEVNULL)
        os.replace(part, small)
        print("small copy of the cloud photo", flush=True)


PLATES = "https://repo.gplates.org/webdav/pmm/muller2022/"
GWS = "https://gws.gplates.org/"
BIRD = "https://raw.githubusercontent.com/fraxen/tectonicplates/master/GeoJSON/PB2002_"
BORDER_TYPES = {"MidOceanRidge": 1, "ContinentalRift": 1, "SubductionZone": 2, "OrogenicBelt": 3, "Suture": 3,
                "Transform": 4, "Fault": 4}
# Places for the unit test. The GPlates service gives their positions in the past.
PLACES = [("Edinburgh", -3.19, 55.95), ("New York", -74.0, 40.7), ("Mumbai", 72.9, 19.1), ("Sydney", 151.2, -33.9),
          ("Cape Town", 18.4, -33.9), ("Rio de Janeiro", -43.2, -22.9), ("Moscow", 37.6, 55.8), ("Beijing", 116.4, 39.9),
          ("South Pole", 0.0, -89.9), ("Cairo", 31.2, 30.0)]


def line_bytes(points):
    """Store a line on the sphere as 16-bit numbers in units of 0.01 degree (about 1 km)."""
    out = [struct.pack("<H", len(points))]
    for lon, lat in points:
        lon = (lon + 180) % 360 - 180
        out.append(struct.pack("<hh", round(lon*100), round(lat*100)))
    return b"".join(out)


def plate_history():
    """Shapes and rotations of the plates in the last 1000 million years."""
    def unzip(name):
        z = zipfile.ZipFile(io.BytesIO(get(PLATES + name + ".zip")))
        return z.read(z.namelist()[-1]).decode("utf8", "replace")

    # One rotation in each line: moving plate, age, latitude and longitude of the pole, angle, fixed plate.
    with new_file("plate_rotations.csv") as f:
        w = csv.writer(f)
        w.writerow("plate age lat lon angle fixed".split())
        for line in unzip("Rotations").splitlines():
            c = line.split("!")[0].split()
            if len(c) >= 6 and c[0] not in ("999", "0"):
                w.writerow([int(c[0]), *(f"{float(v):g}" for v in c[1:5]), int(c[5])])
    shapes, n = [], 0
    for x in unzip("StaticPolygons").split("<gml:featureMember>")[1:]:
        kind = 0 if re.search(r"<gpml:(\w+)", x).group(1) == "Basin" else 1  # 0 sea floor, 1 continent
        plate = int(re.search(r"reconstructionPlateId>.*?<gpml:value>(\d+)", x, re.S).group(1))
        ages = re.findall(r"<gml:timePosition[^>]*>([^<]*)<", x.split("<gml:validTime>")[1])
        start = 9999 if "Past" in ages[0] else float(ages[0])
        for ring in re.findall(r"<gml:exterior>.*?<gml:posList[^>]*>([^<]*)<", x, re.S):
            v = [float(a) for a in ring.split()]
            pts = [(v[i + 1], v[i]) for i in range(0, len(v) - 2, 2)]  # GPML stores the latitude first
            if len(pts) > 2:
                shapes.append(struct.pack("<IBxh", plate, kind, min(round(start*4), 32000)) + line_bytes(pts))
                n += len(pts)
    with new_file("plate_shapes.bin", binary=True) as f:
        f.write(struct.pack("<4sI", b"QCPS", len(shapes)) + b"".join(shapes))
    print("plate shapes", len(shapes), "points", n, flush=True)


def plate_borders():
    """Borders between the plates for each 5 million years, with their type."""
    def one(age):
        raw = json.loads(get(f"{GWS}topology/plate_boundaries?time={age}&model=MULLER2022"))
        out = []
        for q in raw["features"]:
            g, kind = q["geometry"], BORDER_TYPES.get(q["properties"].get("type"), 0)
            # The teeth of a subduction zone point to the plate that stays on top: 1 = left side, 2 = right.
            side = {"Left": 1, "Right": 2}.get(q["properties"].get("polarity"), 0)
            for part in g["coordinates"] if g["type"] == "MultiLineString" else [g["coordinates"]]:
                pts = [part[0]] + [b for a, b in zip(part, part[1:]) if a != b]
                if len(pts) > 1:
                    out.append(struct.pack("<BB", kind, side) + line_bytes(pts))
        print("plate borders", age, flush=True)
        return struct.pack("<HH", age, len(out)) + b"".join(out)

    ages = range(0, 1001, 5)
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        parts = list(pool.map(one, ages))
    with new_file("plate_borders.bin", binary=True) as f:
        f.write(struct.pack("<4sI", b"QCPB", len(parts)) + b"".join(parts))
    with new_file("plates_check.csv") as f:
        w = csv.writer(f)
        w.writerow("place lon lat age oldlon oldlat".split())
        points = ",".join(f"{lon},{lat}" for _, lon, lat in PLACES)
        for age in (20, 50, 100, 150, 250, 400, 600, 900):
            q = json.loads(get(f"{GWS}reconstruct/reconstruct_points/?points={points}&time={age}&model=MULLER2022"))
            for (name, lon, lat), old in zip(PLACES, q["coordinates"]):
                if old and abs(old[0]) <= 360 and abs(old[1]) <= 90:
                    w.writerow([name, lon, lat, age, *old])


def plates_now():
    """Plates of today: shapes, poles (relative to the Pacific plate) and measured borders."""
    poles = {}
    for line in get("http://peterbird.name/oldFTP/PB2002/PB2002_poles.dat.txt").decode("latin1").splitlines():
        c = line.split()
        if len(c) >= 4 and len(c[0]) == 2:
            try:
                poles[c[0]] = [float(v) for v in c[1:4]]
            except ValueError:
                continue
    poles["PA"] = [90.0, 0.0, 0.0]
    shapes, names = [], {}
    for q in json.loads(get(BIRD + "plates.json"))["features"]:
        code, g = q["properties"]["Code"], q["geometry"]
        names[code] = q["properties"]["PlateName"]
        for part in g["coordinates"] if g["type"] == "MultiPolygon" else [g["coordinates"]]:
            shapes.append((code, part[0][:-1]))
    codes = sorted(names)
    with new_file("plates_now.csv") as f:
        w = csv.writer(f)
        w.writerow("code name lat lon rate".split())  # rate in degrees per million years
        for c in codes:
            w.writerow([c, names[c], *poles[c]])
    with new_file("plates_now.bin", binary=True) as f:
        f.write(struct.pack("<4sI", b"QCPN", len(shapes)))
        for c, pts in shapes:
            f.write(struct.pack("<H", codes.index(c)) + line_bytes(pts))
    # OSR ridge, OTF transform, SUB subduction, CRB rift, CTF continental transform, CCB collision, OCB closing sea
    with new_file("plate_steps.csv") as f:
        w = csv.writer(f)
        w.writerow("lon1 lat1 lon2 lat2 plates type speed azimuth height age".split())
        for q in json.loads(get(BIRD + "steps.json"))["features"]:
            p = q["properties"]
            w.writerow([p["STARTLONG"], p["STARTLAT"], p["FINALLONG"], p["FINALLAT"], p["PLATEBOUND"], p["STEPCLASS"],
                        p["VELOCITYLE"], p["VELOCITYAZ"], int(p["ELEVATION"]), int(p["SEAFLOORAG"])])
    print("plates of today", len(codes), flush=True)


def quakes():
    """Large earthquakes and volcanoes. They mark the plate borders."""
    text = get("https://earthquake.usgs.gov/fdsnws/event/1/query?format=csv&starttime=1900-01-01"
               "&minmagnitude=6.5&orderby=time-asc").decode()
    with new_file("earthquakes.csv") as f:
        w = csv.writer(f)
        w.writerow("jd lon lat depth mag".split())
        for r in csv.DictReader(io.StringIO(text)):
            y, m, d = int(r["time"][:4]), int(r["time"][5:7]), int(r["time"][8:10])
            hour = int(r["time"][11:13]) + int(r["time"][14:16])/60
            a = (14 - m)//12  # calendar date to Julian date (Fliegel and Van Flandern)
            jdn = d + (153*(m + 12*a - 3) + 2)//5 + 365*(y + 4800 - a) + (y + 4800 - a)//4 - (y + 4800 - a)//100 \
                + (y + 4800 - a)//400 - 32045
            w.writerow([f"{jdn - .5 + hour/24:.3f}", f"{float(r['longitude']):.2f}", f"{float(r['latitude']):.2f}",
                        round(float(r["depth"] or 0)), r["mag"]])
    api, items, page, pages = "https://www.ngdc.noaa.gov/hazel/hazard-service/api/v1/volcanolocs?page=", [], 1, 1
    while page <= pages:  # the server gives 200 volcanoes for each page
        q = json.loads(get(api + str(page)))
        items += q["items"]
        page, pages = page + 1, q["totalPages"]
    with new_file("volcanoes.csv") as f:
        w = csv.writer(f)
        w.writerow("name type lon lat height".split())
        for r in items:
            if r.get("latitude") is not None and r.get("longitude") is not None:
                w.writerow([r["name"].replace(",", ""), r.get("morphology") or "", r["longitude"], r["latitude"],
                            r.get("elevation") or 0])
    print("volcanoes", len(items), flush=True)


def tectonics():
    plate_history()
    plates_now()
    quakes()
    plate_borders()


# ---------------------------------------------------------------- molecules of life
# name in the program, entry of the Protein Data Bank, "a" = the complete biological assembly, options:
#   chains=AB   only these chains        membrane   turn the protein, so that z is the normal of the membrane
#   rna, solid  see the comments in structures()
MOLECULES = [
    # Parts of the complete cell. Most of them come from bacteria that are related to the cell of the program.
    ("ribosome", "7P6Z", ""), ("rna_polymerase", "6ALH", ""), ("atp_synthase", "6N2Y", "membrane"),
    ("ef_tu", "1TTT", "a"), ("gapdh", "1GD1", "a"), ("ldh", "1LDN", "a"), ("pyruvate_kinase", "2E28", "a"),
    ("enolase", "1W6T", "a"), ("pgk", "1PHP", ""), ("tim", "1BTM", ""), ("hpr", "1PTF", ""),
    ("thioredoxin", "2TRX", "chains=A"), ("dnak", "2KHO", ""), ("synthetase", "1SER", ""),
    ("rnase", "3ZQ4", "a"), ("ftsh", "2CE7", "a"), ("abc", "2HYD", "membrane"), ("secy", "5AWW", "membrane"),
    ("pts", "5IWS", "a membrane"), ("binding", "2DRI", ""), ("trna", "1EHZ", ""),
    # Proteins that fold, and larger objects that have many parts
    ("protein_g", "1PGB", ""), ("ubiquitin", "1UBQ", ""), ("myoglobin", "1A6M", ""), ("gfp", "1EMA", ""),
    ("haemoglobin", "4HHB", ""), ("nucleosome", "1KX5", ""), ("virus", "1A34", ""),
]
AMINO = dict(ALA="A", ARG="R", ASN="N", ASP="D", CYS="C", GLN="Q", GLU="E", GLY="G", HIS="H", ILE="I", LEU="L",
             LYS="K", MET="M", PHE="F", PRO="P", SER="S", THR="T", TRP="W", TYR="Y", VAL="V", MSE="M")
BASE = dict(A="a", C="c", G="g", U="u", DA="a", DC="c", DG="g", DT="t")
# How well each amino acid likes fat (Kyte and Doolittle 1982). It shows which part of a protein is in the membrane.
FATTY = dict(A=1.8, R=-4.5, N=-3.5, D=-3.5, C=2.5, Q=-3.5, E=-3.5, G=-.4, H=-3.2, I=4.5, L=3.8, K=-3.9, M=1.9,
             F=2.8, P=-1.6, S=-.8, T=-.7, W=-.9, Y=-1.3, V=4.2)
NUMBER = dict(H=1, C=6, N=7, O=8, NA=11, MG=12, P=15, S=16, CL=17, K=19, CA=20, MN=25, FE=26, ZN=30, SE=34)


def cached(url, name):
    """Return the bytes at a URL. Keep a copy in data/raw, thus a second run does not load the server again."""
    path = os.path.join(RAW, name)
    if not os.path.exists(path):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        data = get(url)
        with open(path + ".part", "wb") as f:
            f.write(data)
        os.replace(path + ".part", path)
    with open(path, "rb") as f:
        return f.read()


def cif_words(text):
    """Split an mmCIF file into words. A word in quotes, or between two lines that start with ";", can have spaces."""
    lines = iter(text.split("\n"))
    for line in lines:
        if line.startswith(";"):
            part = [line[1:]]
            for more in lines:
                if more.startswith(";"):
                    break
                part.append(more)
            yield " ".join(part)
        elif "'" in line or '"' in line or "#" in line:
            for m in re.finditer(r"""'((?:[^']|'(?=\S))*)'(?=\s|$)|"((?:[^"]|"(?=\S))*)"(?=\s|$)|(#.*)|(\S+)""", line):
                if m[3] is None:
                    yield m[1] if m[1] is not None else m[2] if m[2] is not None else m[4]
        else:
            yield from line.split()


def cif_table(text, name):
    """Return the rows of one table of an mmCIF file as dictionaries."""
    at = text.find("\n" + name + ".")
    if at < 0:
        return []
    if text[:at].rstrip().endswith("loop_"):  # many rows: first the names of the columns, then the values
        end = re.search(r"\n(#|loop_|data_)", text[at + 1:])
        words = list(cif_words(text[at + 1:at + 1 + (end.start() if end else len(text))]))
        keys = [w[len(name) + 1:] for w in words if w.startswith(name + ".")]
        values = words[len(keys):]
        return [dict(zip(keys, values[k:k + len(keys)])) for k in range(0, len(values) - len(keys) + 1, len(keys))]
    end = re.search(r"\n(#|loop_|data_)", text[at + 1:])  # one row: name and value in turn
    words = list(cif_words(text[at + 1:at + 1 + (end.start() if end else len(text))]))
    return [{words[k][len(name) + 1:]: words[k + 1] for k in range(0, len(words) - 1, 2)}]


def structure(entry, assembly):
    """Download one structure. Return its chains: [name, kind, [(letter, [(element, x, y, z, role)])]].

    kind: 0 protein, 1 RNA, 2 DNA, 3 small molecule or ion. role: 1 = the atom that marks the path of the chain (CA or P).
    """
    name = f"{entry}-assembly1.cif.gz" if assembly else f"{entry}.cif.gz"
    text = gzip.decompress(cached("https://files.rcsb.org/download/" + name, "pdb/" + name)).decode()
    entity = {e["id"]: e.get("pdbx_description", "") for e in cif_table(text, "_entity")}
    chains, at = [], {}
    for a in cif_table(text, "_atom_site"):
        # Water, hydrogen, second positions of the same atom and extra models are not necessary.
        if a["label_comp_id"] in ("HOH", "DOD") or a["type_symbol"] in ("H", "D") or a["label_alt_id"] not in ".?A1":
            continue
        if a.get("pdbx_PDB_model_num", "1") != "1" and not assembly:
            continue
        comp, model = a["label_comp_id"], a.get("pdbx_PDB_model_num", "1")
        key = (a["label_asym_id"], model)
        poly = a["label_seq_id"] not in ".?"
        kind = 3 if not poly else 1 if comp in ("A", "C", "G", "U") else 2 if comp in ("DA", "DC", "DG", "DT") else None
        if key not in at:
            at[key] = len(chains)
            chains.append([entity.get(a["label_entity_id"], ""), kind if kind is not None else 0, [], None])
        c = chains[at[key]]
        if poly and kind is None and c[1] == 3:
            c[1] = 0
        res = (a["label_seq_id"], a["auth_seq_id"], comp)
        if c[3] != res:
            c[3] = res
            c[2].append((AMINO.get(comp) or BASE.get(comp) or "x", []))
        atom = a["label_atom_id"]
        role = 1 if poly and (atom == "CA" and c[1] == 0 or atom == "P" and c[1] in (1, 2)) else \
            2 if poly and atom in ("N", "C", "O", "O5'", "C5'", "C4'", "C3'", "O3'", "OP1", "OP2") else 0
        c[2][-1][1].append((NUMBER.get(a["type_symbol"].upper(), 6), *(float(a["Cartn_" + q]) for q in "xyz"), role))
    return [c[:3] for c in chains], text


def turn_to_membrane(chains):
    """Turn a membrane protein, so that z is the normal of the membrane, z = 0 is its middle and +z is outside.

    The method: a slab of 3 nm must contain as many fatty residues of the surface as possible, and few others.
    """
    res = []
    for c in chains:
        for letter, atoms in c[2]:
            for a in atoms:
                if a[4] == 1 and c[1] == 0:
                    res.append((a[1], a[2], a[3], FATTY.get(letter, 0)))
    # Only residues at the surface touch the fat. They have few neighbours.
    cells = {}
    for r in res:
        cells.setdefault(tuple(int(v // 10) for v in r[:3]), []).append(r)
    near = []
    for r in res:
        k = [int(v // 10) for v in r[:3]]
        n = sum(1 for x in (-1, 0, 1) for y in (-1, 0, 1) for z in (-1, 0, 1)
                for q in cells.get((k[0] + x, k[1] + y, k[2] + z), ()) if sum((q[i] - r[i]) ** 2 for i in range(3)) < 100)
        near.append(n)
    limit = sorted(near)[len(near) // 2]
    surface = [r for r, n in zip(res, near) if n <= limit]
    best = (-1e9,)
    for i in range(1500):  # directions on a half sphere
        z = (i + .5) / 1500
        a, q = i * 2.399963, math.sqrt(1 - z * z)
        u = (q * math.cos(a), q * math.sin(a), z)
        p = sorted((dot(r[:3], u), r[3]) for r in surface)
        total = [0]
        for _, h in p:
            total.append(total[-1] + h)
        hi = 0
        for lo in range(len(p)):
            while hi < len(p) and p[hi][0] < p[lo][0] + 30:
                hi += 1
            inside = total[hi] - total[lo]
            best = max(best, (2 * inside - total[-1], u, p[lo][0] + 15))
    _, u, mid = best
    # The larger part of these proteins is inside the cell. Thus -z must point to it.
    below = sum((dot(r[:3], u) < mid - 15) - (dot(r[:3], u) > mid + 15) for r in res)
    if below < 0:
        u, mid = tuple(-v for v in u), -mid
    s = unit(cross(u, (1, 0, 0) if abs(u[0]) < .8 else (0, 1, 0)))
    t = cross(u, s)
    cx = [sum(r[i] for r in res) / len(res) for i in range(3)]
    ox, oy = dot(cx, s), dot(cx, t)
    for c in chains:
        c[2] = [(l, [(a[0], dot(a[1:4], s) - ox, dot(a[1:4], t) - oy, dot(a[1:4], u) - mid, a[4]) for a in atoms])
                for l, atoms in c[2]]


def lipids():
    """Make the three most important fats of the membrane from the lengths and angles of their bonds.

    z is the normal of the membrane. The heads are near z = 19 angstrom and the tails end near z = 1.
    """
    def tail(x, y, z, n, phase):  # a zigzag chain of n carbon atoms that goes down
        return [(6, x + (.44 if (k + phase) % 2 else -.44), y, z - 1.27 * k, 1 if k == n // 2 else 0) for k in range(n)]

    def choline(x, y, z):  # a phosphate group and a choline group
        return [(8, x, y, z, 0), (15, x + .6, y + .4, z + 1.5, 0), (8, x + 1.8, y - .5, z + 1.7, 0),
                (8, x - .5, y + 1.2, z + 2.3, 0), (8, x + 1.2, y + 1.6, z + 2.0, 0), (6, x + 2.2, y + 2.1, z + 3.0, 0),
                (6, x + 3.4, y + 2.6, z + 2.3, 0), (7, x + 4.4, y + 3.3, z + 3.1, 0), (6, x + 5.6, y + 3.8, z + 2.4, 0),
                (6, x + 4.9, y + 2.3, z + 4.1, 0), (6, x + 3.8, y + 4.4, z + 3.8, 0)]

    def phosphate(x, y, z):
        return [(8, x, y, z, 0), (15, x + .5, y + .3, z + 1.5, 0), (8, x + 1.8, y - .4, z + 1.8, 0), (8, x - .6, y + 1.0, z + 2.3, 0)]

    sm = tail(-2.4, 0, 18.2, 15, 0) + tail(2.4, 0, 17.0, 16, 1) + [
        (6, -1.6, .3, 19.5, 0), (8, -2.3, 1.4, 19.9, 0), (6, -.2, 0, 20.0, 0), (7, .6, 0, 18.8, 0), (8, 3.1, 1.0, 17.8, 0),
        (6, .2, .9, 21.1, 0)] + choline(-.4, .8, 22.4)
    half = lambda x: tail(x - 2.4, 0, 17.8, 16, 0) + tail(x + 2.4, 0, 17.0, 16, 1) + [
        (8, x - 1.4, .3, 18.9, 0), (8, x - 3.4, 1.1, 18.4, 0), (6, x - .9, 0, 20.2, 0), (6, x + .6, .2, 20.0, 0),
        (8, x + 1.3, .4, 18.7, 0), (8, x + 3.4, 1.0, 17.7, 0), (6, x + 1.0, .9, 21.2, 0)] + phosphate(x + .3, .9, 22.4)
    cl = half(-4.8) + half(4.8) + [(6, -2.4, .6, 25.0, 0), (6, -.2, 1.0, 25.6, 0), (8, -.2, 2.2, 26.3, 0), (6, 2.0, .8, 25.2, 0)]
    # Cholesterol is stiff. Thus the coordinates of the chemical dictionary of the PDB are correct as they are.
    rows = cached("https://files.rcsb.org/ligands/download/CLR_ideal.sdf", "pdb/CLR_ideal.sdf").decode().split("\n")
    atoms = [(NUMBER[r.split()[3].upper()], *(float(v) for v in r.split()[:3])) for r in rows[4:4 + int(rows[3][:3])]]
    atoms = [a for a in atoms if a[0] > 1]
    o = next(a for a in atoms if a[0] == 8)
    far = max(atoms, key=lambda a: sum((a[i] - o[i]) ** 2 for i in (1, 2, 3)))
    u = unit(tuple(o[i] - far[i] for i in (1, 2, 3)))
    s = unit(cross(u, (1, 0, 0) if abs(u[0]) < .8 else (0, 1, 0)))
    t = cross(u, s)
    mid = [sum(a[i] for a in atoms) / len(atoms) for i in (1, 2, 3)]
    top = dot(o[1:4], u)
    chol = [(a[0], dot(a[1:4], s) - dot(mid, s), dot(a[1:4], t) - dot(mid, t), dot(a[1:4], u) - top + 18.5, 0) for a in atoms]
    return [(n, [[label, 3, [("x", a)]]]) for n, label, a in (
        ("cholesterol", "Cholesterol", chol), ("sphingomyelin", "Sphingomyelin", sm), ("cardiolipin", "Cardiolipin", cl))]


def base_pairs():
    """Cut the four kinds of base pair out of a measured DNA helix (1BNA).

    The coordinates use the standard frame of a pair (Olson et al. 2001). z is the axis of the helix and x points to the
    major groove. The line between the two sugar atoms C1' is parallel to y and 2.48 angstrom away from the axis.
    """
    chains, _ = structure("1BNA", False)
    a, b = [c[2] for c in chains if c[1] == 2]
    n = len(a)
    found = {}
    for i in range(3, n - 3):
        pair = (a[i], b[n - 1 - i])
        # The order of the atoms is P OP1 OP2 O5' C5' C4' O4' C3' O3' C2' C1', then the flat base.
        base = [q[1:4] for r in pair for q in r[1][11:]]
        mid = [sum(v[e] for v in base) / len(base) for e in range(3)]
        d = [tuple(v[e] - mid[e] for e in range(3)) for v in base]
        ahead = tuple(a[i + 1][1][10][e + 1] - a[i - 1][1][10][e + 1] for e in range(3))
        z = (0, 0, 0)  # the normal of the flat bases: the mean of many vector products
        for x in range(len(d)):
            for y in range(x):
                c = cross(d[x], d[y])
                s = 1 if dot(c, ahead) > 0 else -1
                z = tuple(z[e] + s * c[e] for e in range(3))
        z = unit(z)
        p, q = pair[0][1][10][1:4], pair[1][1][10][1:4]
        y = tuple(p[e] - q[e] for e in range(3))
        y = unit(tuple(y[e] - dot(y, z) * z[e] for e in range(3)))
        x = cross(y, z)
        o = tuple((p[e] + q[e]) / 2 + 2.48 * x[e] for e in range(3))
        local = lambda v: (v[0], *(sum((v[e + 1] - o[e]) * w[e] for e in range(3)) for w in (x, y, z)), v[4])
        found.setdefault(pair[0][0] + pair[1][0], []).append([(r[0], [local(v) for v in r[1]]) for r in pair])
    # Use the pair whose phosphates are nearest to their mean place. The second strand is the mirror of the first one.
    spot = lambda s: [(s[0][1][0][1], s[0][1][0][2], s[0][1][0][3]), (s[1][1][0][1], -s[1][1][0][2], -s[1][1][0][3])]
    every = [v for k in found.values() for s in k for v in spot(s)]
    mean = [sum(v[e] for v in every) / len(every) for e in range(3)]
    out = []
    for k in ("at", "ta", "gc", "cg"):
        best = min(found[k], key=lambda s: sum((v[e] - mean[e]) ** 2 for v in spot(s) for e in range(3)))
        out.append(("pair_" + k, [[f"Base pair {k[0].upper()}-{k[1].upper()}", 2, [r]] for r in best]))
    print("base pairs: the phosphates are %.2f angstrom from the axis" % math.hypot(mean[0], mean[1]), flush=True)
    return out


def genome():
    """Write data/genome.bin (2 bits for each letter: A C G T) and data/genes.csv of the bacterium JCVI-syn3A.

    This cell has the smallest known genome of all cells that grow and divide in a laboratory.
    """
    text = cached("https://eutils.ncbi.nlm.nih.gov/entrez/eutils/efetch.fcgi?db=nuccore&id=CP016816.2"
                  "&rettype=gbwithparts&retmode=text", "CP016816.gb").decode()
    table, letters = text.split("\nORIGIN")
    letters = re.sub(r"[^acgt]", "", letters)
    bits = bytearray((len(letters) + 3) // 4)
    for k, c in enumerate(letters):
        bits[k >> 2] |= "acgt".index(c) << (2 * (k & 3))
    with new_file("genome.bin", True) as f:
        f.write(struct.pack("<I", len(letters)) + bits)
    n = 0
    with new_file("genes.csv") as f:
        w = csv.writer(f)
        w.writerow("first last strand kind gene product".split())
        for m in re.finditer(r"\n     (CDS|tRNA|rRNA|ncRNA|tmRNA) +(\S+)((?:\n {21}.*)+)", table):
            place = [int(v) for v in re.findall(r"\d+", m[2])]
            field = {k: " ".join(v.split()) for k, v in re.findall(r'/(\w+)="([^"]*)"', m[3])}
            w.writerow([place[0], place[-1], "-" if "complement" in m[2] else "+", "protein" if m[1] == "CDS" else m[1],
                        field.get("gene", ""), field.get("product", "").replace(",", " ")])
            n += 1
    print("genome:", len(letters), "letters,", n, "genes", flush=True)


def structures():
    """Write data/molecules.bin (atoms of all molecules), data/virus.csv (places of the 60 parts of the virus shell)."""
    genome()
    todo = []
    for name, entry, options in MOLECULES:
        chains, text = structure(entry, "a" in options.split())
        for o in options.split():
            if o.startswith("chains="):
                keep = [c for c in chains if c[1] != 3][:len(o) - 7]
                chains = keep
        if "membrane" in options:
            turn_to_membrane(chains)
        elif name == "virus":
            # The file has one of 60 equal parts. The operators of the file give the places of all parts.
            ops = cif_table(text, "_pdbx_struct_oper_list")
            # The middle of the shell is the origin. Thus each operator is a pure rotation.
            ops = [o for o in ops if o["id"].isdigit()]
            if len(ops) != 60 or any(abs(float(o[f"vector[{i}]"])) > .01 for o in ops for i in (1, 2, 3)):
                raise RuntimeError("the file of the virus does not have 60 pure rotations")
            with new_file("virus.csv") as f:
                w = csv.writer(f)
                w.writerow("xx xy xz yx yy yz zx zy zz".split())
                w.writerows([o[f"matrix[{i}][{j}]"] for i in (1, 2, 3) for j in (1, 2, 3)] for o in ops)
        else:  # put the centre of mass at the origin
            p = [q[1:4] for c in chains for r in c[2] for q in r[1]]
            mid = [sum(v[i] for v in p) / len(p) for i in range(3)]
            chains = [[c[0], c[1], [(l, [(q[0], *(q[i + 1] - mid[i] for i in range(3)), q[4]) for q in atoms]) for l, atoms in c[2]]]
                      for c in chains]
        todo.append((name, chains))
        print("structure", name, entry, sum(len(r[1]) for c in chains for r in c[2]), "atoms", len(chains), "chains", flush=True)
    todo += base_pairs() + lipids()
    text = lambda t, n: t.encode("ascii", "replace")[:n - 1].ljust(n, b"\0")
    with new_file("molecules.bin", True) as f:
        f.write(b"QCM1" + struct.pack("<I", len(todo)))
        for name, chains in todo:
            res = [(k, r) for k, c in enumerate(chains) for r in c[2]]
            f.write(text(name, 20) + struct.pack("<III", len(chains), len(res), sum(len(r[1]) for _, r in res)))
            for c in chains:
                f.write(text(c[0], 47) + bytes([c[1]]))
            for k, r in res:  # chain, letter, number of atoms
                f.write(struct.pack("<HBB", k, ord(r[0]), len(r[1])))
            for _, r in res:  # position in 0.01 angstrom, element, role
                for a in r[1]:
                    f.write(struct.pack("<hhhBB", *(round(v * 100) for v in a[1:4]), a[0], a[4]))


# ---------------------------------------------------------------- the worm C. elegans
WORM = "https://zenodo.org/api/records/6460375/files/nih_ls.zip/content"
# Type of a cell and the names in the anatomy list that select it. The first line that fits is the correct one.
TISSUES = [
    ("gut", ["intestinal cell"]), ("throat", ["pharyngeal cell"]), ("muscle", ["muscle cell"]), ("nerve", ["neuron"]),
    ("support", ["neuronal sheath cell", "socket cell", "accessory cell", "glial cell"]),
    ("skin", ["hypodermal cell", "hypodermis", "seam cell", "epithelial cell", "interfacial epithelial cell"]),
]


class RemoteFile(io.RawIOBase):
    """A file on a web server that looks like a local file. It loads only the blocks that a reader asks for."""

    def __init__(self, url):
        self.url, self.at, self.block = url, 0, {}
        with self.ask(0, 0) as r:
            self.size = int(r.headers["Content-Range"].split("/")[1])

    def ask(self, first, last):
        for k in range(6):
            try:
                req = urllib.request.Request(self.url, headers={"User-Agent": "QuantumCosmos-fetch/1.0",
                                                                "Range": f"bytes={first}-{last}"})
                r = urllib.request.urlopen(req, timeout=120)
                if r.status != 206:
                    raise RuntimeError("the server does not send parts of a file")
                return r
            except urllib.error.HTTPError as err:
                if err.code != 429 or k == 5:
                    raise
                # 429 = too many requests. Wait as long as the server asks for.
                time.sleep(min(int(err.headers.get("Retry-After") or 60), 300) + 2)

    def seekable(self):
        return True

    def readable(self):
        return True

    def tell(self):
        return self.at

    def seek(self, offset, whence=0):
        self.at = offset + (0, self.at, self.size)[whence]
        return self.at

    def readinto(self, out):
        n = min(len(out), self.size - self.at)
        if n <= 0:
            return 0
        k = self.at >> 18  # blocks of 256 kB
        if k not in self.block:
            with self.ask(k << 18, min((k + 1 << 18) - 1, self.size - 1)) as r:
                self.block[k] = r.read()
        part = self.block[k][self.at - (k << 18):][:n]
        out[:len(part)] = part
        self.at += len(part)
        return len(part)


def worm_files():
    """Return {minute: text} with the positions of all cells of one embryo.

    The archive has 26 GB, because it also has the pictures of the microscope. The tables that we need are next to
    each other in it. Thus one request for 41 MB is sufficient.
    """
    folder = os.path.join(RAW, "worm")
    os.makedirs(folder, exist_ok=True)
    if len(os.listdir(folder)) < 379:
        src = RemoteFile(WORM)
        items = [i for i in zipfile.ZipFile(io.BufferedReader(src, 1 << 16)).infolist()
                 if "nih_diSPIM_deconv_1/tracks/nuclei/t" in i.filename]
        first = min(i.header_offset for i in items)
        last = max(i.header_offset + 30 + len(i.filename) + 400 + i.file_size for i in items)
        with src.ask(first, last) as r:
            data = r.read()
        for i in items:
            head = data[i.header_offset - first:]
            n, extra = struct.unpack("<HH", head[26:30])
            body = head[30 + n + extra:][:i.compress_size]
            if i.compress_type:
                body = zlib.decompress(body, -15)
            if zlib.crc32(body) != i.CRC:
                raise RuntimeError(f"{i.filename}: the data have an error")
            with open(os.path.join(folder, os.path.basename(i.filename)), "wb") as f:
                f.write(body)
    out = {}
    for name in sorted(os.listdir(folder)):
        with open(os.path.join(folder, name), encoding="utf-8", errors="replace") as f:
            out[int(name[1:4])] = f.read()
    return out


def anatomy():
    """Read the list of all cells of the worm (WormBase). Return {name in the family tree: (type, name, text)}."""
    terms, cur = {}, {}
    for line in cached("http://purl.obolibrary.org/obo/wbbt.obo", "wbbt.obo").decode().split("\n"):
        key, _, value = line.partition(": ")
        if line.startswith("["):
            cur = {"up": [], "name": "", "text": "", "tree": ""}
        elif key == "id":
            terms[value] = cur
        elif key == "name":
            cur["name"] = value
        elif key == "def":
            cur["text"] = value.split('"')[1]
        elif key == "synonym" and "lineage name: " in value:
            cur["tree"] = re.search(r"lineage name: ([\w.]+)", value)[1]
        elif key == "is_a" or key == "relationship" and value.startswith("part_of"):
            cur["up"].append(value.split(" ! ")[0].split(" ")[-1])

    def above(ident, seen):
        for u in terms.get(ident, {"up": []})["up"]:
            if u not in seen:
                seen.add(u)
                above(u, seen)
        return seen

    out = {}
    for ident, t in terms.items():
        tree = t["tree"] or (t["name"][:-8] if t["name"].endswith(" nucleus") else "")
        if not tree:
            continue
        groups = {terms[u]["name"] for u in above(ident, set()) if u in terms}
        kind = next((k for k, names in TISSUES if groups & set(names)), "")
        # The nucleus of a cell is "part of" the cell. The entry of the cell has the short name and the better text.
        cell = next((terms[u] for u in t["up"] if u in terms and not t["tree"] and terms[u]["name"] != "Nucleus"), t)
        old = out.get(tree)
        if not old or t["tree"] or not old[0]:
            out[tree] = (kind or (old[0] if old else ""), cell["name"], cell["text"])
    return out


def embryo():
    """Write data/worm_cells.csv (family tree and type of each cell) and data/worm_tracks.bin (its positions)."""
    track = {}
    for minute, text in worm_files().items():
        for line in text.split("\n"):
            c = [v.strip() for v in line.split(",")]
            if len(c) > 9 and c[1] == "1":  # column 1 = the cell is valid; 0.1625 micrometres for each pixel
                track.setdefault(c[9], {})[minute] = tuple(float(v) * .1625 for v in c[5:8])
    kinds = anatomy()

    def mother(name):
        """The names are the family tree: each letter is one division (a = front, p = back, l = left, r = right ...)."""
        special = {"AB": "P0", "P1": "P0", "EMS": "P1", "P2": "P1", "MS": "EMS", "E": "EMS", "C": "P2", "P3": "P2",
                   "D": "P3", "P4": "P3", "Z2": "P4", "Z3": "P4"}
        return special.get(name) or name[:-1]

    names = sorted(track, key=lambda n: (min(track[n]), n))
    index = {n: k for k, n in enumerate(names)}
    children = {}
    for n in names:
        children.setdefault(mother(n), []).append(n)
    end = max(max(t) for t in track.values())
    lost = [n for n in names if mother(n) not in index and mother(n) != "P0"]
    if lost:
        raise RuntimeError(f"cells without a mother: {lost}")
    with new_file("worm_cells.csv") as f, new_file("worm_tracks.bin", True) as g:
        w = csv.writer(f)
        w.writerow("tree mother first last kind name text".split())
        for n in names:
            t = track[n]
            first, last = min(t), max(t)
            # Fill the few minutes without a measurement, then remove the noise of one pixel with a mean of 5 minutes.
            p = []
            for m in range(first, last + 1):
                if m in t:
                    p.append(t[m])
                else:
                    a, b = max(q for q in t if q < m), min(q for q in t if q > m)
                    p.append(tuple(t[a][i] + (t[b][i] - t[a][i]) * (m - a) / (b - a) for i in range(3)))
            weight = (1, 3, 4, 3, 1)
            for k in range(len(p)):
                q = [(p[k + d], weight[d + 2]) for d in range(-2, 3) if 0 <= k + d < len(p)]
                s = sum(v for _, v in q)
                g.write(struct.pack("<hhh", *(round(100 * sum(a[i] * v for a, v in q) / s) for i in range(3))))
            kind, name, text = kinds.get(n, ("", "", ""))
            if n in ("P2", "P3", "P4", "Z2", "Z3"):
                kind = "germ"
            if n in ("AB", "MS", "E", "C", "D", "EMS", "P1", "P2", "P3", "P4"):
                name, text = n, "One of the first cells"
            if n not in children and last < end - 8:
                kind = "dies"
            elif n in children:
                kind = "" if kind != "germ" else kind
            w.writerow([n, index.get(mother(n), -1), first, last, kind or ("other" if n not in children else ""),
                        name if name != n + " nucleus" else "", text[:110].replace("\n", " ")])
    print("worm:", len(names), "cells,", end, "minutes", flush=True)


if __name__ == "__main__":
    os.makedirs(TEX, exist_ok=True)
    os.makedirs(DATA, exist_ok=True)
    parts = {"planets": planets, "moons": moons, "small": small, "stars": stars, "atoms": atoms, "textures": textures,
             "maps": maps, "tectonics": tectonics, "molecules": structures, "worm": embryo}
    for part in (sys.argv[1:] or parts):
        parts[part]()
