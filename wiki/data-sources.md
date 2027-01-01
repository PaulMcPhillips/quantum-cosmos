title: Where the data come from
section: Data
order: 1
summary: Every measurement in the program, its source and its licence, from JPL to the Protein Data Bank.
see: scene-evolution, start, scene-universe, scene-worm, maths-ephemeris, maths-weather, maths-snow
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
| 29 molecules and machines | RCSB Protein Data Bank | CC0 |
| Genome of the cell JCVI-syn3A | GenBank, NCBI | Public domain |
| Paths of the 1332 cells of the worm | Moyle and others 2021 | CC BY 4.0 |
| Names of the cells of the worm | WormBase anatomy | CC BY 4.0 |
| Sea temperature of the Earth, by month | NOAA PSL, OISST v2, 1981-2010 mean | Public domain |
| Rainfall of the Earth, by month | NOAA PSL, GPCP v2.3, 1981-2010 mean | Public domain |
| Air temperature over land, by month | NOAA PSL, GHCN_CAMS, 1981-2010 mean | Public domain |
| 288 outlines of life-forms, by more than 100 authors | PhyloPic (https://www.phylopic.org). The file `data/evolution/pictures.txt` names the author and the licence of each one | CC0, public domain, CC BY 4.0, CC BY 3.0 |
| Names and ages of the geological periods | International Chronostratigraphic Chart v2024/12, International Commission on Stratigraphy | Facts, with the source |
| Ice on the sea, by month | NOAA PSL, OISST v2, 1982-2010 mean | Public domain |
| Rain and snow over land, by month | GPCC, Deutscher Wetterdienst, Precipitation Climatology 2022, 1981-2010 | CC BY 4.0 |
| Rain in the mountains, and humidity, by month | CHELSA V2.1, Karger and others 2017, 1981-2010 | CC0 |
| Glaciers and ice shelves | Natural Earth | Public domain |
| Lakes (made from the planet map) | Solar System Scope (INOVE) | CC BY 4.0 |
| Ground of the Earth without snow (from 12 monthly pictures; the planet map chose the places) | NASA Earth Observatory, Blue Marble Next Generation (Reto Stöckli) | Public domain |
| Picture of the ice on the sea | NASA Worldview, Global Imagery Browse Services (GIBS), part of ESDIS | Public domain |

## The licences

The code, the shaders and the tools are under the **MIT licence**. The data are not: each set keeps the
licence of its source. Ten of them have a licence with conditions:

- The star catalogue is **CC BY-SA 4.0**.
- The plates of today are **ODC-By**.
- 66 of the 288 drawings of life-forms are **CC BY 4.0** or **CC BY 3.0**. The other ones are free for all uses.
- The planet maps, the photo of the clouds, the map of the lakes, the rain of GPCC, the plates of the last 1000
  million years, and the paths and the names of the cells of the worm are **CC BY 4.0**.

The texts of the licences:

- CC BY 4.0: https://creativecommons.org/licenses/by/4.0/
- CC BY 3.0: https://creativecommons.org/licenses/by/3.0/
- CC BY-SA 4.0: https://creativecommons.org/licenses/by-sa/4.0/
- ODC-By 1.0: https://opendatacommons.org/licenses/by/1-0/

The planet maps are not changed. The files in the folder `data` from sources with these licences are changed:
the tools made them smaller, chose a part of them, or mixed them with other data. The star catalogue comes from
The Astronomy Nexus (astronexus).

The drawings are changed: the tool made them smaller, and the program paints them and gives them light.

Name the source and the licence when you use them. A changed star catalogue must also keep its licence.

## The folder

The folder `data` holds the files in small, plain formats: CSV for tables, simple binary files for large
arrays, and four pictures. The pictures show the clouds, the ground without snow, the ice on the sea and the
glaciers. `tools/fetch_data.py` builds the files again from the public sources. Two more scripts build the climate
of the Earth: `tools/fetch-climate.ps1` for the sea temperature and the rainfall, and `tools/fetch-seasons.ps1` for
the snow and the ice. Thus you can see exactly where each number came from.

> Where no measurement exists, the program says so. Each article in the section "Maths" names the model it
uses and what it leaves out.
