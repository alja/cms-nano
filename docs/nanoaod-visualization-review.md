# cms-nano: what more to visualize from NanoAOD

December 2026

cms-nano shows 8 collections today. NanoAOD v9 to v15 offer about 80. About 11 more can be added with a config entry alone, and about 6 more drawings can be adapted from the FireworksWeb proxy builders.

## How cms-nano makes a collection

A collection is a name `N` listed in `cmap.json`. cms-nano builds it from the `Events` tree branches with two patterns (`CmsNanoAod.cxx`, `MamaCollection`):

- `^N_(.*)$` matches the members. Everything after the first `_` is the member name.
- `^nN$` is the counter. With it, the collection has one entry per object ("vec" below). Without it, it has one entry per event ("one"), e.g. MET, PV or the trigger bits.
- `EventInfo` is the exception: it takes `run`, `luminosityBlock` and `event`.

So the candidate collections of a file are the words before the first `_` of its branch names. Entries with `"trigger": true` (HLT, L1) are not collections: their `N_*` branches are read as trigger bits for the trigger view and filter, and no classes are generated for them.

The proxy builders in `NanoProxyBuilders.h` are templates that check which members a class has:

| Builder | Needs |
| --- | --- |
| CandidateProxyBuilder | `pt`, `eta`, `phi`; charge from `charge` or `pdgId`; starts at `vx`, `vy`, `vz` if present |
| VertexProxyBuilder | `x`, `y`, `z` where present |
| METProxyBuilder | `pt`, `phi` |
| JetProxyBuilder | `pt`, `eta`, `phi`; `chHEF` if present |
| MuonProxyBuilder, ElectronProxyBuilder | `pt`, `eta`, `phi`, charge |

A collection whose members fit one of these needs only a `cmap.json` entry. Any change to `cmap.json` changes what is compiled, so all class layouts get new keys: a new build, `pin-layouts.sh` and a deploy. Changes are best made in batches.

## Sample files

27 files were scanned: the 26 files of `pin-files.txt` (one per class layout, on CERN EOS, numbered here in their order there) and `BTag_100.root`, standard 2026 data. A version marked * is inferred from the processing name; the others are in the path. The 2025–26 files are counted as v15; their paths name no version.

| Version | # | Type | Dataset / processing | Events |
| --- | --- | --- | --- | --- |
| v9 | 10 | data JME | Run2016B DoubleMuon JMENanoAODv9 | 18k |
| v9 | 13 | data | Run2016B SingleMuon NanoAODv9 | 977k |
| v9 | 22 | MC | RunIILowPUSummer20UL17 DiPhoton | 320k |
| v10 | 03 | MC | Run3Summer22EE B0ToDstarTauNu | 982 |
| v11 | 08 | data | Run2022A EGamma ReRecoNanoAODv11 | 96 |
| v11 | 12 | MC | Run3Winter23 B0ToDstarTauNu * | 73k |
| v11.9 | 11 | data | Run2023C Muon0 PromptNanoAODv11p9_v1 | 1.4M |
| v11.9 | 21 | data | Run2023A Muon0 PromptNanoAODv11p9_v2 | 41 |
| v12 | 04 | data | Run2022A DoubleMuon 22Sep2023 * | 2.5k |
| v12 | 15 | MC | Run3Summer22 ADD-monojet | 3k |
| v12 | 18 | data | Run2023C Muon0 PromptNanoAODv12_v3 | 1.2M |
| v12.5 | 23 | data JME | Run2022C Muon JMENano12p5 | 644k |
| v13 | 24 | MC | Run3Summer22EE ADDGravTo2G | 169k |
| v14 | 05 | MC | RunIII2024Summer24 Ato2Mu * | 50k |
| v14 | 09 | data | Run2024C EGamma0 2024CDEReprocessing-v2 * | 855k |
| v14 | 16 | data JME | Run2024C JetMET0 ECAL_CC_HCAL_DI_JMENano * | 147 |
| v15 Run2 | 06 | data JME | Run2016G JetHT UL2016_JMENanoAODv15 | 462k |
| v15 Run2 | 07 | data BTV | Run2016C JetHT HIPM_UL2016_BTVNanoAODv15 | 252k |
| v15 Run2 | 17 | MC | RunIISummer20UL16 APV bbH to ZZ to 4L | 53k |
| v15 Run2 | 26 | data | Run2016E JetHT HIPM_UL2016_NanoAODv15 | 689k |
| 2025–26 | 01 | data BTV | Run2026D JetMET0 PromptBTVNano | 413k |
| 2025–26 | 02 | data MuoPOG | Run2026C Muon0 PromptMuoPOGNano | 394k |
| 2025–26 | 14 | data | Run2026A Muon0 PromptReco | 5 |
| 2025–26 | 19 | data EGM | Run2026C EGamma0 PromptEGMNano | 882k |
| 2025–26 | 20 | MC RelVal | CMSSW_15_0_0 TenTau 2025 | 9k |
| 2025–26 | 25 | data JME | Run2026B Muon0 PromptJMENano | 489k |
| 2025–26 | 27 | data | BTag_100.root, standard 2026 data (scouting) | 100 |

The MuoPOG flavour (02) has no Jet, Electron, Photon or MET: only Muon and Track among the objects.

## Collections in cmap.json today

All 8 collections are in the sample files; a file that lacks one leaves it out of the display.

| Collection | Kind | NanoAOD versions | Files without it |
| --- | --- | --- | --- |
| PV | one | all (v9–v15) | none |
| Muon | vec | all (v9–v15) | none |
| Jet | vec | all (v9–v15) | MuoPOG |
| Electron | vec | all (v9–v15) | MuoPOG |
| Photon | vec | all (v9–v15) | MuoPOG |
| CaloMET | one | all (v9–v15) | MuoPOG |
| BeamSpot | one | v10–v15 | the three v9 files |
| GenPart | vec | all (v9–v15), MC only | all data files |

HLT and L1 are also in `cmap.json`, as trigger entries. They are in all 27 files; the v9 low-PU MC file has only 3 HLT bits.

## Collections that can be added

The collections below fit the existing builders, need a small builder change, or need a new builder. Efforts are rough estimates; the rebuild and testing of one batch is most of group 1.

### 1. Config only, existing builder (about 1–2 hours for the batch)

| Collection | Builder | Members | NanoAOD versions |
| --- | --- | --- | --- |
| Tau | Candidate | pt eta phi charge | all (v9–v15); not MuoPOG |
| boostedTau | Candidate | pt eta phi charge | all (v9–v15); not MuoPOG |
| SV | Vertex | x y z | all (v9–v15), every file |
| OtherPV | Vertex | z only | all (v9–v15), every file |
| PuppiMET | MET | pt phi | all (v9–v15); not MuoPOG |
| MET | MET | pt phi | v9–v13 only |
| PFMET | MET | pt phi | v14–v15 only (renamed from MET) |
| IsoTrack | Candidate | pt eta phi charge | all (v9–v15), every file |
| LowPtElectron | Electron or Candidate | pt eta phi charge | all (v9–v15); not MuoPOG |
| GenJet | Jet | pt eta phi | all (v9–v15), MC only |
| GenVisTau, GenDressedLepton | Candidate | pt eta phi, charge or pdgId | all (v9–v15), MC only |
| Track | Candidate | pt eta phi charge vx vy vz | v15, 2026 MuoPOG only |

MET needs two entries: `MET` for v9–v13 and `PFMET` for v14–v15. Each file shows the one it has. Likewise RawMET became RawPFMET and TkMET became TrkMET in v14; ChsMET is gone.

### 2. Config plus a small builder change (about half a day to a day)

| Collection | What it needs | NanoAOD versions |
| --- | --- | --- |
| FatJet, SubJet | cone radius 0.8; JetProxyBuilder fixes it at 0.2 | all (v9–v15); not MuoPOG |
| GenJetAK8 | same | all (v9–v15), MC only |
| TrigObj | no charge, so drawn as straight lines; a marker or cone builder using `id` and `filterBits` | all (v9–v15), every file |
| L1Mu, L1EG, L1Jet, L1Tau, L1EtSum | existing builders | prompt data only: v11.9, v12 prompt (2023), 2026 PromptReco |

### 3. A new builder (about 1–2 days each)

| Collection | Why | NanoAOD versions |
| --- | --- | --- |
| Supercluster | `energy`, `eta`, `phi`, no `pt`: needs a calorimeter-deposit builder | v15, 2026 EGM only |
| PFCand | hundreds per event: needs a pt filter and a performance check | v15 only (Run2 UL and 2025–26); not MuoPOG |
| Proton, PPSLocalTrack | forward detector data, outside the drawn detector | most data files |

Proton is really two vector collections, `Proton_multiRP` and `Proton_singleRP`, with counters `nProton_multiRP` and `nProton_singleRP`. The first-word rule sees one single "Proton"; naming the full `Proton_multiRP` in `cmap.json` works.

### Not worth adding

- CorrT1METJet: only `rawPt`, no `pt`, so it isn't drawn.
- SoftActivityJet, FsrPhoton, the DeepMET and raw MET variants, TauProd.
- FatJetPFCand, JetSVs, JetPFCands, FatJetSVs, PFCands: index and link tables of the BTV files.
- The trigger and flag bit groups: HLT, L1, Flag, DST, Dataset, L1Reco, L1RePack, L1simulation, MC.
- Branches without `_` are never collections: `run`, `event`, `genWeight`, `SoftActivityJetHT*`, v9 `fixedGridRho*`, and the weight arrays `PSWeight`, `LHEPdfWeight`, `LHEScaleWeight`, `LHEReweightingWeight`.

## Drawings from the FireworksWeb proxy builders

About six FireworksWeb drawings can be rebuilt from NanoAOD members. They add to what cms-nano draws; none replaces a cms-nano builder. Each builder draws from a reco object; for each, the table names the NanoAOD members that can stand in, and the versions that have them.

### Already in cms-nano

| FireworksWeb builder | cms-nano equivalent |
| --- | --- |
| FWJetProxyBuilder | JetProxyBuilder: cone and calo bars, plus synthetic tracks |
| FWMETProxyBuilder | METProxyBuilder |
| FWCandidateProxyBuilder, FWGenParticleProxyBuilder | CandidateProxyBuilder |
| FWTrackProxyBuilder | CandidateProxyBuilder, which starts at `vx`, `vy`, `vz` when present |
| FWMuonProxyBuilder (the muon track) | MuonProxyBuilder |
| FWVertexProxyBuilder (the point) | VertexProxyBuilder |

### New drawings

| What | FireworksWeb builder | NanoAOD members | NanoAOD versions | Effort |
| --- | --- | --- | --- | --- |
| Photon as an ECAL energy bar, not a straight neutral line | FWPhotonProxyBuilder (`makeRhoPhiSuperCluster`, `makeRhoZSuperCluster`) | `x_calo`, `y_calo`, `z_calo`, `energyRaw`, `etaWidth`, `phiWidth` | v10–v15; not v9, not MuoPOG | about 1 day |
| Electron: track plus supercluster bar | FWElectronProxyBuilder | SC eta = `eta + deltaEtaSC`; energy `rawEnergy` or `ecalEnergy` | `deltaEtaSC` all; `rawEnergy` v13–v15; `superclusterEta` v15 | about half a day, reusing the photon bar |
| Supercluster collection | the same supercluster drawing | `energy`, `eta`, `phi`, `etaWidth`, `phiWidth` | v15, 2026 EGM only | about 2 hours once the bar exists |
| Calo towers: objects filled into an eta–phi histogram, drawn in 3D, RPhi and RhoZ | FWCandidateTowerProxyBuilder | pt, eta, phi of Jet, Photon, Electron, Tau, PFCand | all; PFCand v15 only | about 1 day; the calo scene (`REveCalo3D`, projected into RPhi and RhoZ) is in the event display already, it needs a `nanoaod::` template builder |
| Vertex error ellipsoid ("Draw Ellipse", "Scale Ellipse") | FWVertexProxyBuilder | `PVBS_cov00` … `cov22`, `x`, `y`, `z` | v14–v15 | about half a day |
| SV flight direction ("Draw Pseudo Track") | FWVertexProxyBuilder | SV `pt`, `eta`, `phi`, `x`, `y`, `z`, `dlen` | all | about 2–3 hours |
| Beam spot as a line along z, ±sigmaZ | FWBeamSpotProxyBuilder (an ellipse of the x, y, z widths) | `z`, `sigmaZ`, `zError` only; no x, y or their widths | v10–v15 | about 1–2 hours |
| Lepton tracks from their impact point, not the origin | FWTrackProxyBuilder (starts at the track vertex) | `IPx`, `IPy`, `IPz` (Muon, Electron); `dxy`, `dz` everywhere | IP v14–v15; `dxy`, `dz` all | about 2 hours, in the Candidate and Muon builders |
| Gen particles from the generated vertex | FWGenParticleProxyBuilder (starts at the vertex) | GenPart has no vx; the event's `GenVtx_x`, `GenVtx_y`, `GenVtx_z` | all, MC only | about 2 hours; `genPartIdxMother` and `statusFlags` could also colour or filter decay chains |

## FireworksWeb builders with no NanoAOD data

NanoAOD stores no hits, segments, clusters or detector ids, so these builders have nothing to draw from:

- Muon chamber rec hits and segments (CSC, DT, RPC, GEM, ME0), and the chambers FWMuonBuilder matches to a muon.
- ECAL, HCAL and HGCal rec hits, CaloTower, CaloCluster, HGCal multiclusters, tracksters.
- SiStrip and Phase-2 clusters, track rec hits, trajectory seeds.
- Conversions. Photon has only the `hasConversionTracks` flag.
- All of SimData: SimTrack, SimVertex, SimHit, TrackingParticle, CaloParticle.

## Suggested order of work

1. One `cmap.json` batch: Tau, SV, PuppiMET, MET and PFMET, IsoTrack, GenJet, plus FatJet with an 0.8 cone. This takes the display from 8 to about 15 collections, in every version.
2. Photon and Electron supercluster bars: the most visible change, for v10–v15.
3. Calo towers for Jet, Photon and Electron, using the calo scene that is already there.
4. The small vertex drawings: beam-spot line, SV flight direction, PVBS ellipsoid.

Steps 2 to 4 change `NanoProxyBuilders.h`, so they also need a new build, `pin-layouts.sh` and a deploy. Doing them with the `cmap.json` batch saves a round.
