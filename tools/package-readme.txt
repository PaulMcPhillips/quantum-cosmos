Quantum Cosmos {VERSION}
A simulator from the quarks in a proton to galaxies that collide.

START
  Unpack the complete zip file into a folder first. Use a folder where you can
  write, and not C:\Program Files: the game keeps your systems and your
  missions in its own folder.

  QuantumCosmos.exe   the game with the guided tour
  CosmosEditor.exe    the editor with panels, handles and charts

THE WIKI
  Press F2 in either program. The wiki holds 72 articles: how to use the game
  and the editor, what each scene shows, and the equations behind it.
  It opens at the article for the scene that you are in.
  Each setting with a (?) shows a short text. One click opens the full article.
  The programs read the articles from the folder wiki. Keep it beside the
  programs.

YOU NEED
  Windows 10 (version 1903 or later) or Windows 11.
  A graphics card with OpenGL 4.5. Keep the driver new.
  A processor with AVX2. Intel makes them since 2013 and AMD since 2015. Some
  Pentium and Celeron models do not have it.
  The Microsoft Visual C++ Redistributable (x64). Many computers have it. If
  the program does not start, or closes at once, install the newest version:
  https://aka.ms/vc14/vc_redist.x64.exe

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
  Windows can show the message "Windows protected your PC", because the
  programs have no signature. Each new program without one gets this message.
  Press "More info" and then "Run anyway". Do this only when your copy comes
  from the release page of the project (see the link at the end). When Smart
  App Control of Windows 11 is on, it can block the programs completely.

  The first start of a scene can need up to 10 seconds, because the graphics
  driver must translate the shaders. All later starts are fast.

IF SOMETHING IS WRONG
  Start the program in a command window. It then names the file that it
  cannot open. QuantumCosmos.exe --version gives the version.

SOURCE CODE AND DATA LICENCES
  https://github.com/PaulMcPhillips/quantum-cosmos
  The code is under the MIT licence; see LICENSE in this folder. The texts
  for the libraries inside the programs are in LICENCES-libraries.txt.
  The data keep the licences of their sources. README-full.md names each
  source, and so does the wiki article "Where the data come from".
