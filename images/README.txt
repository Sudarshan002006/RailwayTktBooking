RailTkt - optional city photos
==============================

Every picture on the site can be drawn by the C program itself, so this
folder may stay empty. If a photo for a city is placed here, the site uses
the photo instead of the drawing - no code change and no restart needed.

File names
----------
  city-<slug>.jpg      (also accepted: .jpeg  .webp  .png)

<slug> is the station name in lower case with every space or symbol turned
into a dash:

  New Delhi        ->  city-new-delhi.jpg
  Mumbai Central   ->  city-mumbai-central.jpg
  Agra             ->  city-agra.jpg

Tips
----
- Landscape photos about 1280 pixels wide (progressive JPEG, quality ~75) work
  best; keep each file under
  8 MB (larger files are ignored). The site crops them to fit each frame.
- Only lower-case letters, digits and dashes are allowed in the name.
- List the photographer and licence of every photo in CREDITS.md in this
  folder; the site shows that file on its "Photo credits" page (/credits).
- To use another folder, start the program with the IMAGES_DIR environment
  variable set to its path.
