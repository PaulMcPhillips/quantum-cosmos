title: Where the data come from
section: Data
order: 1
summary: Every measurement in the program, its source and its licence, from JPL to the Protein Data Bank.
see: start, scene-universe, scene-worm, maths-ephemeris
tags: data, sources, licence, jpl, pdb, nasa, credit

The program invents as little as possible. Where a measurement exists, it uses the measurement.

| Data | Source | Licence |
|---|---|---|
| Positions of planets and moons | JPL Horizons (DE441) | Public |
| 17 241 asteroids, 22 comets | JPL Small-Body Database | Public |
| 109 400 stars | HYG database v4.1 | CC BY-SA 4.0 |
| Elements | PubChem | Public |
| 3 558 nuclides | IAEA, AME2020 | Public, name the source |
| Planet maps | Solar System Scope (INOVE) | CC BY 4.0 |
| Photo of the clouds of the Earth (a smaller copy of the map) | Solar System Scope (INOVE) | CC BY 4.0 |
| Heights and moon maps | NASA, USGS, NOAA ETOPO1 | Public domain |
| Plates of the last 1000 million years | Müller and others 2022 | CC BY 4.0 |
| Plates of today | PB2002, Bird 2003 | ODC-By |
| Earthquakes and volcanoes | USGS, NOAA NCEI | Public domain |
| 24 molecules and machines | RCSB Protein Data Bank | CC0 |
| Genome of the cell JCVI-syn3A | GenBank, NCBI | Public domain |
| Paths of the 1332 cells of the worm | Moyle and others 2021 | CC BY 4.0 |
| Names of the cells of the worm | WormBase anatomy | CC BY 4.0 |
| Sea temperature of the Earth, by month | NOAA PSL, OISST v2, 1981-2010 mean | Public domain |
| Rainfall of the Earth, by month | NOAA PSL, GPCP v2.3, 1981-2010 mean | Public domain |

## The licences

The code, the shaders and the tools are under the **MIT licence**. The data are not: each set keeps the
licence of its source. Three of them ask for more than a name:

- The star catalogue is **CC BY-SA 4.0**.
- The plates of today are **ODC-By**.
- The planet maps and the plate reconstruction are **CC BY 4.0**.

Name the source when you use them.

## The folder

The folder `data` holds the files in small, plain formats: CSV for tables and simple binary files for
large arrays. `tools/fetch_data.py` builds them again from the public sources, thus you can see exactly
where each number came from.

> Where no measurement exists, the program says so. Each article in the section "Maths" names the model it
uses and what it leaves out.
