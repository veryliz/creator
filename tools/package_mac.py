"""Assemble a local Apple silicon development bundle in a fresh staging directory."""
from pathlib import Path
import argparse,subprocess,shutil,re

def run(*args):
    return subprocess.check_output([str(a) for a in args],text=True)
parser=argparse.ArgumentParser()
for arg in ("app","qt","mlt","ffmpeg","stage"):
    parser.add_argument("--"+arg,type=Path,required=True)
args=parser.parse_args()
bundle=args.stage/args.app.name
shutil.copytree(args.app,bundle,symlinks=True)
contents=bundle/'Contents'
frameworks=contents/'Frameworks'
plugins=contents/'PlugIns'
resources=contents/'Resources'
frameworks.mkdir()
licenses=Path(__file__).resolve().parents[1]/"licenses"
if licenses.is_dir():
    shutil.copytree(licenses,resources/"Licenses")
exe=contents/'MacOS'/args.app.stem
binaries=[]
def binary(src,dest):
    dest.parent.mkdir(parents=True,exist_ok=True)
    if len(run('lipo','-archs',src).split())>1:
        run('lipo',src,'-thin','arm64','-output',dest)
    else:
        shutil.copyfile(src,dest)
    dest.chmod(0o755)
    binaries.append(dest)
for name in ('QtCore','QtGui','QtWidgets','QtConcurrent','QtDBus'):
    root=frameworks/(name+'.framework')
    version=root/'Versions/A'
    src=args.qt/'lib'/root.name/'Versions/A'
    binary(src/name,version/name)
    shutil.copytree(src/'Resources',version/'Resources')
    (root/'Versions/Current').symlink_to('A')
    for f in (name,'Resources'):
        (root/f).symlink_to('Versions/Current/'+f)
for name in ('platforms/libqcocoa.dylib','platforms/libqoffscreen.dylib','styles/libqmacstyle.dylib','imageformats/libqjpeg.dylib','imageformats/libqgif.dylib','imageformats/libqico.dylib'):
    binary(args.qt/'plugins'/name,plugins/name)
for name in ('libmlt-7.7.dylib','libmlt++-7.7.dylib'):
    binary(args.mlt/'lib'/name,frameworks/name)
for name in ('libmltcore.so','libmltavformat.so'):
    binary(args.mlt/'lib/mlt'/name,plugins/'mlt'/name)
shutil.copytree(args.mlt/'share/mlt',resources/'mlt')
(resources/'qt.conf').write_text('[Paths]\nPrefix = ..\nPlugins = PlugIns\n')
binary(args.ffmpeg,contents/'MacOS/ffmpeg')
binaries.append(exe)
# Resolve the transitive dependencies of SDL, OpenSSL and MLT's avformat module.
for path in binaries:
    edits=[]
    for line in run('otool','-L',path).splitlines()[1:]:
        lib=line.strip().split(' (compatibility')[0]
        if lib.startswith(('/opt/homebrew/','/usr/local/')):
            name=Path(lib).name
            if not (frameworks/name).exists():
                binary(Path(lib),frameworks/name)
                # sdl2-compat opens libSDL3.dylib beside itself at run time, so otool does not list it.
                if name.startswith('libSDL2') and b'libSDL3.dylib' in Path(lib).read_bytes():
                    binary(Path('/opt/homebrew/opt/sdl3/lib/libSDL3.0.dylib'),frameworks/'libSDL3.0.dylib')
                    (frameworks/'libSDL3.dylib').symlink_to('libSDL3.0.dylib')
            edits.extend(['-change',lib,'@rpath/'+name])
        elif lib.startswith('@rpath/'):
            if not (frameworks/lib[len('@rpath/'):]).exists():
                raise RuntimeError('Missing dependency '+lib)
        elif not lib.startswith(('/usr/lib/','/System/','@loader_path/','@executable_path/')):
            raise RuntimeError('Unknown dependency '+lib)
    for rpath in re.findall(r'cmd LC_RPATH\s+cmdsize \d+\s+path (.*?) \(offset',run('otool','-l',path)):
        if rpath.startswith('/'):edits.extend(['-delete_rpath',rpath])
    if path.parent==frameworks:edits.extend(['-id','@rpath/'+path.name])
    if edits:
        run('install_name_tool',*edits,path)
run('xattr','-cr',bundle)
for path in binaries:
    if path!=exe:run('codesign','-f','-s','-',path)
for fw in frameworks.glob('*.framework'):run('codesign','-f','-s','-',fw)
run('codesign','-f','-s','-',bundle)
run('codesign','--verify','--strict','--deep',bundle)
print('Verified',len(binaries),'binaries in',bundle)
