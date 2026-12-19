"""Round-trip sources in isolation. Requires the ordinary client test fixture."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from zipfile import ZipFile, ZIP_DEFLATED, ZIP_STORED

exe, client = (Path(s).resolve() for s in sys.argv[1:])

with tempfile.TemporaryDirectory() as folder:
    root=Path(folder)

    def run(command, source, *args, error=None):
        proc=subprocess.run([exe,command,source,*args],cwd=root,capture_output=True)
        if error:
            assert proc.returncode and not proc.stdout and error in proc.stderr.decode(),proc
            return
        assert not proc.returncode,proc.stderr
        return json.loads(proc.stdout)

    def build(source, *args):
        return run("build",source,"--client",client,"--replace",*args)["nifCrc32"]

    # Equal bytes for compressed and raw payloads, independent of the source name.
    for name in ("3littlebricks","audreyplant1"):
        source=client/"res/BrickModels"/(name+".lxf")
        with ZipFile(source) as z:
            xml=z.read(next(n for n in z.namelist() if n.upper()=="IMAGE100.LXFML"))
        (root/"raw.lxfml").write_bytes(xml)
        expected=build("raw.lxfml")
        for method in (ZIP_DEFLATED, ZIP_STORED):
            with ZipFile(root/"sample.lxf","w",method) as z:
                z.writestr("image100.LXFML",xml)
            assert expected==build("sample.lxf")
    with ZipFile(root/"sample.lxf","a") as z:
        z.writestr("IMAGE100.LXFML",xml)
    run("inspect","sample.lxf",error="ambiguous")
    v2='<LXFML majorVersion="2" minorVersion="1"><Models><Model><Group><Brick brickID="3005" brickRefID="1" materialID="21" /></Group></Model></Models></LXFML>'
    (root/"v2.lxfml").write_text(v2)
    with ZipFile(root/"v2.lxf","w",ZIP_DEFLATED) as z:
        z.writestr("IMAGE100.LXFML",v2)
    assert build("v2.lxfml")==build("v2.lxf")

    pose="0 0 0 1 0 0 0 1 0 0 0 1"
    piece=f"1 16 {pose} 3005.dat\n"
    ref=f"1 4 {pose} part.ldr\n"
    (root/"part.ldr").write_text(piece)
    (root/"Model.v1.LDR").write_text(ref)
    (root/"set.mpd").write_text("0 FILE main.ldr\n"+ref+"0 FILE PART.ldr\n"+piece)
    (root/"single.dat").write_text(f"1 4 {pose} 3005.dat\n")
    run("convert","Model.v1.LDR")
    expected=build("Model.v1.lxfml")
    for n in ("Model.v1.LDR","set.mpd","single.dat"):
        assert build(n)==expected
    # Authored independently. LDraw's top center moves down a brick in LU space.
    (root/"reference.lxfml").write_text(
        '<LXFML versionMajor="5" versionMinor="0"><Bricks><Brick refID="0" designID="3005">'
        '<Part refID="0" designID="3005" materials="21">'
        '<Bone refID="0" transformation="1,0,0,0,1,0,0,0,1,0,-0.96,0"/>'
        '</Part></Brick></Bricks></LXFML>')
    assert build("reference.lxfml")==expected
    (root/"colors.xml").write_text('<LDrawMapping><Material ldraw="4" lego="24"/></LDrawMapping>')
    assert build("set.mpd","--mapping","colors.xml")!=expected
    run("convert","Model.v1.LDR","--replace","--output","part.ldr",error="overwrite")
    assert (root/"part.ldr").read_text()==piece
    (root/"escape.ldr").write_text(f"1 4 {pose} ../part.ldr\n")
    run("convert","escape.ldr",error="unsafe")
    (root/"bad.ldr").write_text(f"1 4 {pose} nonexistent.dat\n")
    run("build","bad.ldr","--client",client,error="missing part")
    assert not (root/"bad.nif").exists()
    print("Raw/ZIP v2/v4/v5, duplicate ZIP, LDR/MPD/DAT, round trips and diagnostics passed")
