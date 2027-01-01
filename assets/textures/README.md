# Planet textures

`tools/fetch_data.py` puts the texture files here. Git does not track them.

| Files | Source | Licence |
|---|---|---|
| `2k_*`, `4k_*`, `8k_*` | Solar System Scope (INOVE), https://www.solarsystemscope.com/textures/ (uses NASA data). Not changed | [Creative Commons Attribution 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `h_moon.png` | NASA Lunar Reconnaissance Orbiter, LOLA instrument, file `ldem_16` (NASA PDS) | Public domain |
| `h_mars.png` | NASA Mars Global Surveyor, MOLA instrument, file `megt90n000eb` (NASA PDS) | Public domain |
| `h_venus.png`, `h_mercury.png` | NASA Magellan and MESSENGER (USGS Astrogeology) | Public domain |
| `h_earth.png` | NOAA ETOPO1 Global Relief Model | Public domain |
| `m_io`, `m_europa`, `m_ganymede`, `m_callisto`, `m_titan`, `m_phobos` | NASA Voyager, Galileo, Cassini, Viking (USGS Astrogeology) | Public domain |
| `m_mimas`, `m_enceladus`, `m_tethys`, `m_dione`, `m_rhea`, `m_iapetus` | NASA/JPL-Caltech/Space Science Institute/Lunar and Planetary Institute, PIA18434 to PIA18439 | Public domain, name the source |
| `m_triton` | NASA/JPL/Lunar and Planetary Institute, PIA18668 | Public domain, name the source |
| `m_pluto`, `m_charon` | NASA/Johns Hopkins University APL/Southwest Research Institute, PIA19858 and PIA19866 | Public domain, name the source |

Changes to the moon maps (`tools/maptool.cpp`):

- The maps are smaller, and longitude 0 is in the centre.
- The original colours are too strong or absent. The tool gives them approximately natural colours.
- No spacecraft photographed some areas of Europa, Ganymede, Callisto, Triton, Pluto and Charon. The tool
  paints these areas with the colours of the area around them. The details there are not real.
