"""Generate the pack and the C identifier list from one ordered manifest."""
import hashlib, json, struct, xml.etree.ElementTree as ET
from pathlib import Path
rows=json.loads(Path('trophies.json').read_text())
assert len(rows)==len(set(r[0] for r in rows))==25
root=ET.Element("trophyconf",version="1.1",platform="psp2",policy="large")
for tag,text in [('npcommid','GDAS00001_00'),('trophyset-version','01.05'),('title-name','VitaGDPS-1p0'),('title-detail','Geometry Dash 1.0 achievements')]:
    ET.SubElement(root,tag).text=text
ET.SubElement(root,"parental-level",{"license-area":"default"}).text="0"
config = ET.fromstring(ET.tostring(root))
for tag in ("title-name","title-detail"):
    config.remove(config.find(tag))
import trophy_art
files={'ICON0.PNG':trophy_art.banner()}
for i,(key,name,detail,tier) in enumerate(rows):
    attrs=dict(id=f'{i:03}',hidden='no',ttype=tier,pid='-1')
    ET.SubElement(config,'trophy',attrs)
    node=ET.SubElement(root,'trophy',attrs)
    ET.SubElement(node,'name').text=name
    ET.SubElement(node,'detail').text=detail
    files[f'TROP{i:03}.PNG']=trophy_art.icon(key,name)
files['TROPCONF.SFM']=ET.tostring(config,encoding='utf-8',xml_declaration=True)
files['TROP.SFM']=ET.tostring(root,encoding='utf-8',xml_declaration=True)
data=bytearray(64*(1+len(files)))
for n,(name,blob) in enumerate(sorted(files.items()),1):
    struct.pack_into('>32sQQ',data,64*n,name.encode(),len(data),len(blob))
    data.extend(blob)
    data.extend(bytes(-len(data)%16))
struct.pack_into('>IIQIII',data,0,0xdca24d00,2,len(data),len(files),64,0)
data[28:48]=hashlib.sha1(data).digest()
Path('extras/TROPHY.TRP').write_bytes(data)
Path('source/achievement_ids.inc').write_text(''.join(json.dumps(r[0])+',\n' for r in rows))

key,title,detail,_=rows[24]
assert key=="geometry.ach.moreGames"
Path("source/bug_report.inc").write_text("".join(
    "#define BUG_"+name+" "+json.dumps(value)+"\n"
    for name,value in [("ID",key),("TITLE",title),("GOAL",detail)]))
