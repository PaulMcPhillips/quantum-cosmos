"""Download the public data that the simulator uses, and convert it to small files.

Only the Python standard library is necessary. Run it from the project folder:
    python tools/fetch_data.py            (all data)
    python tools/fetch_data.py planets    (one part: planets moons small stars atoms textures maps)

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
    NASA/JPL/SSI/LPI     maps of the moons of Saturn, Triton, Pluto and Charon (public domain)
"""
import concurrent.futures, csv, json, math, os, shutil, struct, subprocess, sys, tempfile, time
import urllib.parse, urllib.request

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
]
# Extra dates. The unit tests compare the simulation with JPL at these dates.
CHECK = [2433282.5, 2444239.5, 2451545.0, 2458849.5, 2462502.5, 2469807.5, 2488069.5]


def planets():
    with open(os.path.join(DATA, "planets.csv"), "w", newline="") as f, \
         open(os.path.join(DATA, "planets_check.csv"), "w", newline="") as g:
        w, c = csv.writer(f), csv.writer(g)
        w.writerow("name gm x y z vx vy vz".split())
        c.writerow("name jd x y z".split())
        for name, ident, gm in PLANETS:
            for r in horizons(ident, "500@0", sorted(CHECK + [EPOCH])):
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
    with open(os.path.join(DATA, "moons.csv"), "w", newline="") as f:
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


def small():
    """Asteroids (H < 13) and comets. Angles in degrees, distances in au, times in JD."""
    base = "https://ssd-api.jpl.nasa.gov/sbdb_query.api?full-prec=true&"
    q = {"fields": "full_name,epoch,e,a,i,om,w,ma,H,class", "sb-kind": "a",
         "sb-cdata": json.dumps({"AND": ["H|LT|13"]})}
    rows = json.loads(get(base + urllib.parse.urlencode(q)))["data"]
    with open(os.path.join(DATA, "asteroids.csv"), "w", newline="", encoding="utf-8") as f:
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
    with open(os.path.join(DATA, "comets.csv"), "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow("name epoch e q i om w tp M1 K1".split())
        for r in keep:
            w.writerow([r[0].strip(), *r[1:8], r[8] or 8, r[9] or 10])
    print("comets", len(keep), flush=True)


def stars():
    """Write stars.bin (8 floats for each star) and star_names.csv."""
    text = get("https://raw.githubusercontent.com/astronexus/HYG-Database/main/hyg/CURRENT/hygdata_v41.csv").decode()
    count = 0
    with open(os.path.join(DATA, "stars.bin"), "wb") as f, \
         open(os.path.join(DATA, "star_names.csv"), "w", newline="", encoding="utf-8") as g:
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
    with open(os.path.join(DATA, "elements.csv"), "wb") as f:
        f.write(get("https://pubchem.ncbi.nlm.nih.gov/rest/pug/periodictable/CSV"))
    text = get("https://www-nds.iaea.org/amdc/ame2020/mass_1.mas20.txt").decode()
    with open(os.path.join(DATA, "nuclides.csv"), "w", newline="") as f:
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
            with open(path + ".part", "wb") as f:
                f.write(data)
            if data[:2] != b"\xff\xd8" and data[:4] != b"\x89PNG":
                raise RuntimeError(name + " is not an image")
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
        else:
            command = [tool, "colour", part, *size, raw, *opt]
        subprocess.run(command, check=True, stdout=subprocess.DEVNULL)
        os.replace(part, path)
        os.remove(raw)  # The original files are large, and the game does not need them.
        print("map", name, flush=True)

    os.makedirs(RAW, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        list(pool.map(one, MAPS))


if __name__ == "__main__":
    os.makedirs(TEX, exist_ok=True)
    os.makedirs(DATA, exist_ok=True)
    parts = {"planets": planets, "moons": moons, "small": small, "stars": stars, "atoms": atoms, "textures": textures,
             "maps": maps}
    for part in (sys.argv[1:] or parts):
        parts[part]()
