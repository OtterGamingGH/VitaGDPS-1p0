"""Pack the supplied JPEGs and WebPs and render original game sprites at TRP sizes."""
from pathlib import Path
import subprocess, re
art=Path("extras/trophy-art")
live=Path("extras/sce_sys/livearea/contents")
def png(*args):
    return subprocess.check_output(["convert",*args,"-strip","-depth","8","PNG24:-"])
def banner():
    return png(live/"bg0.png","-resize","320x176^","-gravity","center","-extent","320x176",
               live/"startup.png","-compose","over","-composite")
def icon(key,title):
    webp={"geometry.ach.rate":"Supporter.webp",
          "geometry.ach.jump02":"ilikejumping.webp",
          "geometry.ach.submit":"Creator.webp"}
    if key in webp:
        return png(art/webp[key])
    stem=re.sub('[^A-Za-z0-9]','',title).lower()
    src=next(p for p in art.glob("*.jpg") if p.stem.lower()==stem)
    return png(src)
