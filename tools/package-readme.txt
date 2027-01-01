Quantum Cosmos {VERSION}
A simulator from the quarks in a proton to galaxies that collide.

START
  QuantumCosmos.exe   the game with the guided tour
  CosmosEditor.exe    the editor with panels, handles and charts

THE WIKI
  Press F2 in either program. The wiki holds 69 articles: how to use the game
  and the editor, what each scene shows, and the equations behind it.
  It opens at the article for the scene that you are in.
  Each setting with a (?) shows a short text. One click opens the full article.
  The programs read the articles from the folder wiki. Keep it beside the
  programs.

YOU NEED
  Windows 10 (version 1903 or later) or Windows 11.
  A graphics card with OpenGL 4.5. Keep the driver new.
  The Microsoft Visual C++ 2015-2022 Redistributable (x64). Most computers
  have it. If the program does not start, install it from:
  https://aka.ms/vs/17/release/vc_redist.x64.exe

MAPS OF THE PLANETS
  This package holds no maps, because they need 220 MB. The program starts
  without them, but the planets get invented surfaces. Their weather works
  without the maps too, but the snow and the ice of the Earth need them.
  Get them in one step: open QuantumCosmos-{VERSION}-maps.zip into this folder.
  Or get only the surfaces of the planets (85 MB) from Solar System Scope with
  Python 3:
      python tools/fetch_data.py textures
  With these surfaces alone the Earth has no snow, because its heights are
  missing. To build the heights and the moon maps again, you need the source
  code. See "Maps of the planets" in README-full.md.

FIRST START
  The first start of a scene can need up to 10 seconds, because the graphics
  driver must translate the shaders. All later starts are fast.

IF SOMETHING IS WRONG
  Start the program in a command window. It then names the file that it
  cannot open. QuantumCosmos.exe --version gives the version.

SOURCE CODE AND DATA LICENCES
  https://github.com/PaulMcPhillips/quantum-cosmos
  The code is under the MIT licence; see LICENSE in this folder.
  The data keep the licences of their sources. README-full.md names each
  source, and so does the wiki article "Where the data come from".
