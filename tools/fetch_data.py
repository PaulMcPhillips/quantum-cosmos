"""Download the public data that the simulator uses, and convert it to small files.

Only the Python standard library is necessary. Run it from the project folder:
    python tools/fetch_data.py            (all data)
    python tools/fetch_data.py planets    (one part: planets moons small stars atoms textures maps tectonics)

The part "maps" downloads 1.6 GB and needs the program "maptool". Thus build the project first.

Sources
    JPL Horizons         positions and velocities of the Sun, planets and moons (DE441)
    JPL SBDB             orbits of asteroids and comets
    HYG database v4.1    positions, colours and velocities of 100 000+ stars (CC BY-SA 4.0)
    PubChem              periodic table
    IAEA AME2020         measured masses of all known nuclei
    Solar System Scope   planet textures (CC BY 4.0)
    NASA PDS             heights of the Moon (LRO LOLA) and Mars (MGS MOLA) (public domain)
    USGS Astrogeology    heights of Mercury and Venus, maps of the large moons (public domain)
    NOAA ETOPO1          heights of the Earth and its sea floor (public domain)
    Mueller et al. 2022  plate shapes and plate motion of the last 1000 million years (CC BY 4.0),
                         from the GPlates server; the GPlates Web Service gives the plate borders
    Bird 2003 (PB2002)   plates, borders and speeds of today (digital version of H. Ahlenius, ODC-By)
    USGS                 earthquakes since 1900 with a magnitude of 6.5 or more (public domain)
    NOAA NCEI            volcanoes that were active in the last 12 000 years (public domain)
    NASA/JPL/SSI/LPI     maps of the moons of Saturn, Triton, Pluto and Charon (public domain)
"""
import concurrent.futures, contextlib, csv, io, json, math, os, re, shutil, struct, subprocess, sys, tempfile, time
import urllib.parse, urllib.request, zipfile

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


if __name__ == "__main__":
    os.makedirs(TEX, exist_ok=True)
    os.makedirs(DATA, exist_ok=True)
    parts = {"planets": planets, "moons": moons, "small": small, "stars": stars, "atoms": atoms, "textures": textures,
             "maps": maps, "tectonics": tectonics}
    for part in (sys.argv[1:] or parts):
        parts[part]()
