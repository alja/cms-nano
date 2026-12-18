# cms-nano

Web-based event display for CMS NanoAOD files, built on ROOT's EVE 7 (REve).

cms-nano reads NanoAOD directly: it generates one C++ class per collection from the file's branches, so every branch can be used in tables and filter expressions. The event display itself (views, projections, navigation, tables, GUI) comes from [VSDNano](https://github.com/alja/VSDNano). cms-nano plugs into it as a data provider (`NanoProvider.h`) with its own proxy builders (`NanoProxyBuilders.h`).

![cms-nano event display](docs/cms-nano.png)

## Requirements

- ROOT built from the `window-manager` branch of [alja/root](https://github.com/alja/root), with `root7`, `webgui` and `http` enabled (see below)
- A C++17 compiler (GCC or Clang)
- [nlohmann/json](https://github.com/nlohmann/json) headers (Fedora: `json-devel`, Debian/Ubuntu: `nlohmann-json3-dev`)
- A checkout of the `window-manager` branch of [VSDNano](https://github.com/alja/VSDNano) (see below)
- A web browser to view the display

## Building ROOT

Use the `window-manager` branch of [alja/root](https://github.com/alja/root): recent ROOT `master` plus EVE 7 changes that are not in [root-project/root](https://github.com/root-project/root) yet. It has the window manager (`REveWindowManager`), which lays out the views and lets you rearrange them, and which the `window-manager` branch of VSDNano needs to build. It also has fixes cms-nano needs: without them, for example, a display aborts on files without calorimeter towers, such as NanoAOD, in a Debug build.

```bash
mkdir -p ~/root-dev/master && cd ~/root-dev/master
git clone --branch window-manager https://github.com/alja/root.git root

mkdir build && cd build
cmake -DCMAKE_BUILD_TYPE=Debug \
      -Dbuiltin_openui5=ON \
      -Dbuiltin_mathjax=ON \
      -Dbuiltin_civetweb=ON \
      -Dbuiltin_vdt=ON \
      -Dbuiltin_xrootd=ON \
      ../root
cmake --build . -j$(nproc)
```

`-Dbuiltin_openui5=ON` matters: without it, ROOT configures without the web GUI (it only warns) and EVE 7 can't open a display. `root7`, `webgui` and `http` are on by default. If CMake stops on a missing optional package (for example cfitsio), turn that feature off, e.g. `-Dfitsio=OFF`. Use `-DCMAKE_BUILD_TYPE=RelWithDebInfo` instead of `Debug` if you don't need to debug ROOT itself.

Check the build:

```bash
source ~/root-dev/master/build/bin/thisroot.sh
root-config --version
root-config --features | tr ' ' '\n' | grep -E '^(root7|webgui|http)$'
```

## Building cms-nano

```bash
source ~/root-dev/master/build/bin/thisroot.sh   # in every new shell

git clone --branch window-manager https://github.com/alja/VSDNano.git ~/root-dev/VSDNano
git clone --branch window-manager https://github.com/alja/cms-nano.git
cd cms-nano
make -j$(nproc)
```

Plain `make` builds `evd`, the same as `make evd`.

The Makefile looks for VSDNano in `~/root-dev/VSDNano`. To use another location, pass it to every `make` call, e.g. `make evd VSDNANO=/path/to/VSDNano`. `make evd` builds VSDNano's libraries if they are missing; after changing VSDNano, rebuild it with `make` in its own directory.

The build has two steps:

1. `libCmsNanoAod.so`: generic NanoAOD reading code.
2. `evd`: `NanoProvider` plus VSDNano's event display, linked against VSDNano's `libVsdDict.so` and `libFWDict.so`.

### Generated classes

cms-nano generates one C++ class per collection, with one accessor per branch, e.g. `nanoaod::Jet::pt()`. NanoAOD files differ in the branches of a collection: Jet has 68 members in a standard MC NanoAOD, 65 in data (no generator matching), 104 in JMENano and 299 in BTVNano, and a skim may drop some. The table view and the filter expressions use the accessors, so the classes are generated from the file that is opened, with exactly its members.

The classes, and the proxy builders instantiated for them, are built the first time a file with a given layout is opened, which takes about a minute, and kept in `nano-classes/<key>/`, one directory per layout (see `NanoClassCache.h`). Files with the same layout, such as the files of one production, use the same directory: opening them takes no build. The key is the md5 of what the library is built from:

- the generated classes and `layout.txt`, which come only from the file's Events tree and the config: the collections' branch names and types in file order, and the proxy builders;
- what the compiler sees of them, of the proxy builders and of every header they include (ROOT, VSDNano, cms-nano), after the preprocessor, so comments, indentation and headers that are not included don't count;
- the compiler version and flags, `NanoLayout.mk`, the ROOT version (not the commit) and `SYNTH`.

A ROOT commit or a cms-nano change therefore builds new classes only if it changes what is compiled into them. Computing the key takes about 0.3 s per file open. `layout.txt` in each directory lists the members, and `origin.txt` lists the parts of the key.

`nano-cache` builds them in advance, lists and checks them:

```bash
make nano-cache
./nano-cache --pin file1.root file2.root ...   # build the layouts of these files, keep them
./nano-cache --list                            # the layouts in the cache, their collections and members
./nano-cache --check file.root                 # compare every member, read through the class, with the file
./nano-cache --clean 30                        # remove layouts not used for 30 days, unless pinned
```

Layouts are never removed automatically; `--clean` removes unused ones by hand, and keeps pinned ones while they are current, that is, while their key is still the one a file with their layout gets. `--list` shows which are current. `make cleancache` removes the whole cache.

Branch names go into generated code, so only plain C++ identifiers and the basic leaf types (`Float_t`, `Int_t`, ...) are accepted: a file with another branch name in a collection of the config is refused with a message. A collection whose class lacks a member its proxy builder draws with, e.g. a Jet without `eta()`, is shown in the table but not drawn.

#### Building the layouts before a new version goes live

A new ROOT version, or a change in what is compiled into the classes (see the key above), gives new keys, and a new cms-nano directory starts with an empty cache. For a service, build the common layouts in the new build before switching to it, so that users don't wait for them. `pin-files.txt` lists one file per layout, for NanoAOD v9 to v15 on CERN EOS, and `pin-layouts.sh` builds and pins them, 8 at a time:

```bash
kinit                       # files on EOS need a Kerberos ticket; or -k <keytab> <principal>
./pin-layouts.sh            # the files of pin-files.txt; or ./pin-layouts.sh -j 4 my-files.txt
```

It ends with `PIN-LAYOUTS OK`, or with `PIN-LAYOUTS FAILED` and exit code 1 if a layout could not be built, e.g. because a file was deleted from EOS: replace it in `pin-files.txt` with another file of its dataset and processing. How the list was made, and how to find the layouts of new productions, is described below. Each layout has its own lock, so parallel builds are safe. The 26 layouts of `pin-files.txt` take about 4 minutes, 25 minutes one by one.

After upgrading ROOT, run `make clean` before rebuilding, and also `make clean` in VSDNano: its C++ modules must match the ROOT build.

#### How `pin-files.txt` was made

The list comes from a survey of CERN EOS in December 2026, which only read files and built nothing:

1. Candidate files, 492 in all:
   - for each data era from Run2015 to Run2026 under `/eos/cms/store/data`, up to three primary datasets (out of Muon0, Muon, JetMET0, EGamma0, EGamma, SingleMuon, DoubleMuon, JetHT, MuonEG, BTagMu, ParkingDoubleMuonLowMass0, ZeroBias), and one file of every NANOAOD processing of each;
   - for each MC campaign under `/eos/cms/store/mc` with "Nano" in its name, two datasets, and one file of each of their first two processings;
   - the 2026 prompt data in the POG flavours (BTV, JME, EGM, MuoPOG) and a 2025 RelVal.
2. `./nano-cache --status` gives each file's layout key without building anything. The 492 files have 65 layouts.
3. Only NanoAOD v9 to v15 were kept, the versions documented at https://cms-xpog.docs.cern.ch/autoDoc/. The older formats (the 2018 to 2020 productions and NanoAODv2) were left out. One file was taken per layout, a file with events, and with jets where there was a choice, so that the display can be tested with it.
4. Each layout was built with `./nano-cache --pin` and checked with `./nano-cache --check`.

To find the layouts of new productions that the cache doesn't have yet, list one file of each processing and look at their status, e.g. for the 2026 Muon0 data:

```bash
kinit
E=/eos/cms/store
for p in $E/data/Run2026*/Muon0/NANOAOD/*/; do
  find $p -name '*.root' -size +20k 2>/dev/null | head -1
done > candidates.txt
./nano-cache --status $(cat candidates.txt) > status.txt
grep '^missing' status.txt | awk '!seen[$2]++'    # one file per layout that is not built
```

The second column is the layout key. `ready` means the layout is in the cache. `missing` means it is not, and adding the file to `pin-files.txt` makes `pin-layouts.sh` build it. `none` means the file has no collection of the config, so there is nothing to build. A layout that is in neither the cache nor the list still works: its first user waits about a minute while it is built.

## Running

```bash
make display
```

This builds what is out of date and runs:

```bash
./evd BTag_100.root --fconfig cmap.json
```

`evd` runs without a ROOT prompt; add `--rint` for one in the terminal (TRint), e.g. to inspect the display through `gEve`. It prints a URL, `http://localhost:9092/win1/`. Open it in a browser. If port 9092 is in use (for example by another `evd`), ROOT picks a different port and prints that one instead.

The display starts with four views: 3D and RPhi on top, RhoZ and the table below. To rearrange them, drag a view by its toolbar (the strip with its name and the grip of dots): drop it on the middle of another view to swap the two, near an edge of another view to place it beside it, or outside the browser window to open it in a window of its own (the URL ends in `?Single=<view name>`).

To use a different data file or config:

```bash
make display ROOTFILE=/path/to/nano.root CONFIG=my_config.json
```

### Running on a remote machine

Forward the port over SSH, then open the printed URL locally:

```bash
ssh -L 9092:localhost:9092 user@remote-host
```

## Event display service

`serviceVSDMama` starts event displays on request, one process per user session, for a web front end. It is VSDNano's `FWService` with `NanoProvider` as data provider.

```bash
make -j$(nproc) serviceVSDMama
./serviceVSDMama --port 5556
```

The default port is 5556. The service reads `.rootrc` from the directory it runs in; set the port range of the display web servers there, and HTTPS if the displays are reached through a proxy:

```
WebGui.HttpPortMin: 10000
WebGui.HttpPortMax: 10099
WebGui.UseHttps:    yes
WebGui.ServerCert:  /path/to/server.pem
```

A client sends one JSON request per connection, ending with a newline:

```bash
echo '{"action": "load", "file": "/path/to/nano.root", "config": "/path/to/cmap.json",
       "user": "me", "logdir": "/tmp/logs", "logdirurl": "file:///tmp/logs/"}' | nc localhost 5556
```

The reply gives the port and path of the new display, e.g. `{ 'port'=>10074, 'dir'=>'win1/?token=...', 'key'=>'...', 'log_fname'=>'...' }`, or `'error'` if the file or config can't be used. Starting a display takes about 5 s, plus about a minute the first time a file with a new layout is opened (see [Generated classes](#generated-classes)). `"config"` can be a path or the config itself as a JSON object; collections that the file does not have are left out, see the session log. `{"action": "stop_server"}` stops the service.

### Deploying a new build

A service runs from its build directory, and its classes are in that directory's `nano-classes/`. To deploy a new version of ROOT, VSDNano or cms-nano without users waiting for class builds, build it in a new directory next to the running one, and switch only when all of the following steps have passed:

1. Clone cms-nano into a new directory, e.g. named after its commit, copy the `.rootrc` of the running service into it, and build:

   ```bash
   make -j16 serviceVSDMama evd nano-cache VSDNANO=/path/to/VSDNano
   ```

   `VSDNANO` is needed when VSDNano is not in `~/root-dev/VSDNano` (see [Building cms-nano](#building-cms-nano)). After a ROOT upgrade, run `make clean` in VSDNano first: its C++ modules must match the ROOT build.
2. Build the layouts, as in [Building the layouts before a new version goes live](#building-the-layouts-before-a-new-version-goes-live): `./pin-layouts.sh` for `pin-files.txt`, then `./pin-layouts.sh my-samples.txt` for the files the host offers its users, e.g. the sample buttons of the web front end. Files on EOS need a Kerberos ticket, or `-k <keytab> <principal>`. Both must end with `PIN-LAYOUTS OK`.
3. Check some layouts, at least one data, one MC and one POG flavour (BTV, JME, ...): `./nano-cache --check --events 3 file.root` must end with `CHECK OK`.
4. Start the new service on a spare port, e.g. `./serviceVSDMama --port 5561`, open a display through it (see the request above) and look at it in a browser. The session log must say `NanoClassCache: classes for this layout are in ...`: the layout was in the cache, nothing was built. Stop the service with `{"action": "stop_server"}`.
5. Switch: send `{"action": "stop_server"}` to the running service, which closes its port at once and keeps its open sessions until they end, then start the new build on the same port and repeat step 4 on it.

The old directory is left as it was, with its classes, so going back means starting its service again.

## Data

`BTag_100.root` holds the first 100 events of a BTag NanoAOD sample and is included in the repository so the display works right after cloning. It is the default `ROOTFILE`.

## Configuration

`cmap.json` lists the collections to load and how to draw them:

```json
{
  "collections": [
    { "name": "EventInfo" },
    { "name": "Jet", "proxyBuilder": "nanoaod::JetProxyBuilder<nanoaod::Jet>", "color": 632, "filter": "i.pt() > 20" },
    { "name": "HLT" }
  ]
}
```

- `name` is the NanoAOD collection (branch prefix) name.
- `proxyBuilder` is optional: a class template from `NanoProxyBuilders.h`, instantiated for the collection's class. Collections without one are loaded and shown in tables, but not drawn in 3D.
- `color` is optional: a ROOT color index (632 is `kRed`).
- `filter` is optional: a filter expression on the item `i`, using any generated accessor.
- `var` is optional: proxy-builder parameters shown in the GUI, in VSDNano's format (see `FWDataCollection.h` there).
- `EventInfo` is loaded but not shown as a collection.
- A collection that is not in the data file is skipped, so one config serves files with and without it. `GenPart` (generator particles, drawn by `nanoaod::CandidateProxyBuilder`) is only in simulated samples, not in `BTag_100.root`.
- The collections and proxy builders are part of a layout's key (see [Generated classes](#generated-classes)): adding a collection or changing a proxy builder builds new classes for the files that have it.

The default table columns are set in `NanoProvider::SetupTables()` in `NanoProvider.h`. Columns can also be added in the GUI with "Edit Collection Columns".

## Synthetic jet tracks

`JetProxyBuilder` also draws plausible charged-particle tracks, in the jets' color, inside
each jet. They are generated, not reconstructed: Pythia 8 showers and
hadronizes a q qbar or g g pair (chosen by the quark/gluon score or MC
flavour), FastJet picks the jet, and its constituents are matched to the
NanoAOD jet pT, eta and phi. Generation takes about 0.1 ms per jet, and the jet
seeds the random generator, so a jet always gets the same tracks. See
`SynthTracks.h`.

Switch them off with the `SynthTracks` checkbox in the Jet collection editor,
set their color with the `SynthTrackColor` color picker (in the config a ROOT
color index, e.g. 922 dark gray, 920 light gray, 1 black, 616 magenta; by default
they have their jet's color and follow it, also in dark mode), and hide the softer ones with `SynthTrackMinPt`
(GeV, default 1; 0 draws all of them), or in the config:

```json
{ "name": "Jet", "proxyBuilder": "nanoaod::JetProxyBuilder<nanoaod::Jet>", "color": 400,
  "var": [ { "name": "SynthTracks", "type": "Bool", "val": true },
           { "name": "SynthTrackColor", "type": "Color", "val": 616 },
           { "name": "SynthTrackMinPt", "type": "Double", "val": 2.0 } ] }
```

The generator is `libSynthJetGen.so` in [syntGen](syntGen/) (set `SYNTHGEN` to
use another copy); `make` builds it if missing. It needs Pythia 8 and FastJet,
found in this order:

1. install prefixes given to make: `make evd PYTHIA8=<dir> FASTJET=<dir>`
2. `pythia8-config` and `fastjet-config` in `PATH`, e.g. from an LCG view on cvmfs
3. copies built by `make externals`, which downloads Pythia 8.318 and
   FastJet 3.5.2, checks their SHA-256 and builds them into `external/`
   (git-ignored; about 5 minutes, once)

If none is found, `make` stops and lists these options. To build without
synthetic tracks, and without Pythia 8 and FastJet, use `SYNTH=0`:

```bash
make -j$(nproc) evd SYNTH=0
```

Switching `SYNTH` rebuilds what depends on it. On macOS, if the Command Line
Tools linker cannot use the newest SDK, `make externals` picks an older SDK and
says so; set the same `SDKROOT` for the rest of the build.

syntGen also has the standalone tools used to develop the generator: `jetgen`,
NanoAOD jet dumping and a small HTML event display.

## Make targets

| Target    | What it does |
|-----------|--------------|
| `evd`     | Build the event display |
| `display` | Build and run the event display |
| `serviceVSDMama` | Build the event display service, see `serviceVSDMama.cc` |
| `nano-cache` | Build the tool that builds, lists and checks the generated classes |
| `cleancache` | Remove the generated classes of all layouts (`nano-classes/`) |
| `amtprint`| Build a test program that prints collection contents |
| `externals` | Download and build Pythia 8 and FastJet into `external/` |
| `clean`   | Remove all build outputs and generated classes |
