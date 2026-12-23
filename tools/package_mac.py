"""Assemble a local Apple silicon development bundle in a fresh staging directory."""
from pathlib import Path
import argparse,subprocess,shutil,re,plistlib

def run(*args):
    return subprocess.check_output([str(a) for a in args],text=True)
parser=argparse.ArgumentParser()
for arg in ("app","qt","mlt","ffmpeg","stage"):
    parser.add_argument("--"+arg,type=Path,required=True)
parser.add_argument("--identity",default="-",help="Developer ID Application identity. The default is an ad hoc signature.")
args=parser.parse_args()
bundle=args.stage/args.app.name
shutil.copytree(args.app,bundle,symlinks=True)
contents=bundle/'Contents'
frameworks=contents/'Frameworks'
plugins=contents/'PlugIns'
resources=contents/'Resources'
frameworks.mkdir()
root_dir=Path(__file__).resolve().parents[1]
notices=resources/"Licenses"
shutil.copytree(root_dir/"licenses",notices)
shutil.copyfile(root_dir/"LICENSE",notices/"Creator-LICENSE.txt")
exe=contents/'MacOS'/args.app.stem
binaries=[]
kegs=set()
def binary(src,dest):
    if "Cellar" in src.resolve().parts:
        kegs.add(Path(*src.resolve().parts[:6]))
    dest.parent.mkdir(parents=True,exist_ok=True)
    dest.unlink(missing_ok=True) # Homebrew files are read-only.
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
    # The encoder runs as its own process, so it needs its own path to the bundled libraries.
    if path.name=='ffmpeg':edits.extend(['-add_rpath','@executable_path/../Frameworks'])
    if edits:
        run('install_name_tool',*edits,path)
# Record what is bundled, with its license files and the source it was built from.
qt_version=plistlib.loads((args.qt/'lib/QtCore.framework/Versions/A/Resources/Info.plist').read_bytes())['CFBundleVersion']
mlt_version=re.search(r'Version: (\S+)',(args.mlt/'lib/pkgconfig/mlt-framework-7.pc').read_text())[1]
for sbom in (args.qt/'sbom').glob('qtbase-*[0-9].spdx'):
    shutil.copyfile(sbom,notices/sbom.name)
entries=[f"Qt {qt_version} (LGPL-3.0; components and their licenses are in the .spdx file)\n"
         f"  https://download.qt.io/archive/qt/{qt_version.rsplit('.',1)[0]}/{qt_version}/submodules/qtbase-everywhere-src-{qt_version}.tar.xz",
         f"MLT {mlt_version} (LGPL-2.1 and GPL-2.0-or-later)\n"
         f"  https://github.com/mltframework/mlt/releases/download/v{mlt_version}/mlt-{mlt_version}.tar.gz"]
for keg in sorted(kegs):
    name,version=keg.parts[-2:]
    files=[f for f in keg.iterdir() if re.match('licen[sc]e|copying|copyright|notice',f.name,re.I)]
    formula=keg/'.brew'/(name+'.rb')
    if not files:raise RuntimeError('No license file in '+str(keg))
    folder=notices/name
    folder.mkdir()
    for f in files+[formula]:
        (shutil.copytree if f.is_dir() else shutil.copyfile)(f,folder/f.name)
    entries.append(f"{name} {version} (Homebrew; source and build steps are in {name}/{formula.name})\n  "+re.search(r'^  url "(.*?)"',formula.read_text(),re.M)[1])
if 'Cellar' not in args.ffmpeg.resolve().parts:
    print('Warning: add the notices and source of',args.ffmpeg,'yourself. It is not from Homebrew.')
(notices/'THIRD-PARTY.txt').write_text('Third-party software in this package\n\n'+'\n\n'.join(entries)+'\n')
run('xattr','-cr',bundle)
sign=['codesign','-f','-s',args.identity]
# Notarization needs the hardened runtime. It rejects ad hoc signed libraries, so use it only with an identity.
if args.identity!='-':sign+=['--options','runtime','--timestamp']
for path in binaries:
    if path!=exe:run(*sign,path)
for fw in frameworks.glob('*.framework'):run(*sign,fw)
run(*sign,bundle)
run('codesign','--verify','--strict','--deep',bundle)
print('Verified',len(binaries),'binaries in',bundle)
