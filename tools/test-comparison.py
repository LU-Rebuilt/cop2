"""Compare the UGC icon and the unlabelled area of the Final panel. Requires Pillow."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from PIL import Image

exe,client=(Path(a).resolve() for a in sys.argv[1:])
source=client/"res/BrickModels/newcontent/garden_picnicbench.lxfml"
with tempfile.TemporaryDirectory() as folder:
    d=Path(folder)
    (d/"image.toml").write_text("samples=2\nresolution=512\nthreads=4\nframing=1.27\n")
    for preset in ("BrickBuild","Car","Rocket"):
        result=subprocess.run([exe,"build",source,"--client",client,"--output-dir",d,
                               "--optimize","--replace","--comparison","--icon","icon.png",
                               "--preset",preset,"--config","image.toml"],cwd=d,
                              capture_output=True,check=True)
        report=json.loads(result.stdout)
        assert report["comparison"]["preset"]==preset
        with Image.open(d/(source.stem+".comparison.png")) as sheet, Image.open(d/"icon.png") as icon:
            assert sheet.size==(1536,512) and icon.size==(512,512)
            assert sheet.mode==icon.mode=="RGBA"
            data=sheet.tobytes()
            assert data[:4]==bytes([0,0,0,255])
            assert data[512*4:512*4+4]==bytes([0,0,0,255])
            # The optimized panel has an orange bake caption below its title.
            assert any(sheet.getpixel((512+x,y))[:3]==(255,127,27)
                       for y in range(39,51) for x in range(15,55))
            for panel in range(3):
                assert any(data[4*(y*1536+panel*512+x)]>200 for y in range(12,30) for x in range(10,75))
            a=icon.tobytes()
            b=b"".join(data[(y*1536+1024)*4:((y+1)*1536)*4] for y in range(512))
            # Bench keeps its extents across HSR. Expect identical samples for this fixture.
            assert a[40*2048:]==b[40*2048:], preset
            print(preset,"matching RGBA outside title")
