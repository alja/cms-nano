# 2> /dev/null: targets like 'externals' do not need ROOT
CPPFLAGS := -I$(shell root-config --incdir 2> /dev/null)
CXXFLAGS := -O0 -g -fPIC $(shell root-config --auxcflags 2> /dev/null)


# plain 'make' builds the event display
.DEFAULT_GOAL := evd

ROOTFILE ?= BTag_100.root
CONFIG   ?= cmap.json

# VSDNano provides the event display: managers, views and GUI (ui5/, data/)
VSDNANO  ?= $(HOME)/root-dev/VSDNano

CPPFLAGS += -I$(VSDNANO)

# Synthetic jet tracks drawn by JetProxyBuilder (see SynthTracks.h), generated
# by libSynthJetGen in $(SYNTHGEN) with Pythia 8 and FastJet. Those are found
# as described in syntGen/externals.mk; 'make externals' downloads and builds
# them. SYNTH=0 builds without synthetic tracks and needs neither.
SYNTH    ?= 1
SYNTHGEN ?= $(CURDIR)/syntGen
ifeq ($(SYNTH),1)
  SYNTH_FLAGS  = -DCMSNANO_SYNTH -I$(SYNTHGEN)
  SYNTH_LIB    = $(SYNTHGEN)/libSynthJetGen.so
  SYNTH_LDLIBS = -L$(SYNTHGEN) -Wl,-rpath,$(SYNTHGEN) -lSynthJetGen
endif
CPPFLAGS += $(SYNTH_FLAGS)

# Platform linker options. macOS: libraries are found through @rpath and
# there is no --(no-)as-needed.
UNAME ?= $(shell uname -s)
ifeq ($(UNAME),Darwin)
  SONAME       = -Wl,-install_name,@rpath/$@
  EXE_RPATH    = -Wl,-rpath,@loader_path
  NO_AS_NEEDED =
  AS_NEEDED    =
else
  SONAME       =
  EXE_RPATH    = -Wl,-rpath,'$$ORIGIN'
  NO_AS_NEEDED = -Wl,--no-as-needed
  AS_NEEDED    = -Wl,--as-needed
endif

#===============================================================================
#================= CORE ========================================================
#===============================================================================
CmsNanoAod.o: CmsNanoAod.cxx CmsNanoAod.hxx
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fPIC -c $<


CmsNanoAod_dict.cxx: CmsNanoAod.hxx
	@rm -f CmsNanoAod_dict.cxx
	rootcling -f CmsNanoAod_dict.cxx CmsNanoAod.hxx CmsNanoAod_LinkDef.h

CmsNanoAod_dict.o: CmsNanoAod_dict.cxx
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fPIC -c $<

libCmsNanoAod.so: CmsNanoAod.o CmsNanoAod_dict.o
	$(CXX) -shared $(SONAME) -o $@ \
	    CmsNanoAod.o CmsNanoAod_dict.o \
	    $(shell root-config --libs)

#===============================================================================
#=================== GEN nanoaod CLASSES =======================================
#===============================================================================

gen-classes: TestBootstrap.cxx libCmsNanoAod.so
	$(CXX) ${CPPFLAGS} ${CXXFLAGS} -o $@ TestBootstrap.cxx \
		-L. $(EXE_RPATH) \
		-lCmsNanoAod $(shell root-config --libs)

# The classes depend on the data file and the config, so they are regenerated
# when either changes, see .gen_config.
CmsNanoClasses.cxx: gen-classes .gen_config
	./gen-classes $(ROOTFILE) --fconfig $(CONFIG)

# gen-classes writes the header and both LinkDefs too: EvdNanoClassesLinkDef.h
# for the classes and EvdGuiLinkDef.h for the proxy builders of the
# collections found in the data file.
CmsNanoClasses.hxx EvdNanoClassesLinkDef.h EvdGuiLinkDef.h: CmsNanoClasses.cxx ;

# Records the data file and the config contents, rewritten only when they
# change, so that switching ROOTFILE or CONFIG regenerates the classes.
.gen_config: FORCE
	@{ echo "$(ROOTFILE)"; cat $(CONFIG); } | cmp -s - $@ || { echo "$(ROOTFILE)"; cat $(CONFIG); } > $@


CmsNanoClasses_dict.cxx: CmsNanoClasses.hxx
	@rm -f CmsNanoClasses_dict.cxx
	rootcling -f CmsNanoClasses_dict.cxx CmsNanoClasses.hxx EvdNanoClassesLinkDef.h


CmsNanoClasses.o: CmsNanoClasses.cxx CmsNanoClasses.hxx
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fPIC -c $<

CmsNanoClasses_dict.o: CmsNanoClasses_dict.cxx CmsNanoClasses.hxx
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fPIC -c $<

#===============================================================================
#=================== VISUALIZATION  ============================================
#===============================================================================

# evd and serviceVSDMama do not link the generated classes: each file's
# classes and their proxy builders are built for its layout when a file with
# that layout is first opened, into nano-classes/<key>/ (NanoClassCache.h,
# NanoLayout.mk), and loaded from there. nano-cache builds them in advance,
# lists and checks them.

# Records SYNTH, rewritten only when it changes, so that switching it
# rebuilds what depends on it.
.synth_config: FORCE
	@echo "$(SYNTH)" | cmp -s - $@ || echo "$(SYNTH)" > $@

FORCE:

$(SYNTHGEN)/libSynthJetGen.so:
	$(MAKE) -C $(SYNTHGEN) libSynthJetGen.so

# Download and build Pythia 8 and FastJet into $(SYNTHGEN)/../external
externals:
	$(MAKE) -C $(SYNTHGEN) externals

$(VSDNANO)/libVsdDict.so $(VSDNANO)/libFWDict.so:
	$(MAKE) -C $(VSDNANO) libVsdDict.so libFWDict.so

# evd.cxx and serviceVSDMama.cc (through FWService.h) compile VSDNano's
# evd_main.cc, which includes FWInvMassDialog.cc, and VSDNano headers, e.g.
# FWEventManager.h: rebuild evd and serviceVSDMama when they change
EVD_VSDNANO_SRC = $(VSDNANO)/evd_main.cc $(VSDNANO)/FWInvMassDialog.cc $(wildcard $(VSDNANO)/*.h)

# the class cache: the layout libraries need libCmsNanoAod.so and, with SYNTH, libSynthJetGen.so
CLASS_CACHE = NanoClassCache.h NanoLayout.h NanoLayout.mk libCmsNanoAod.so $(SYNTH_LIB) .synth_config
CACHE_DIRS  = -DVSDNANO_DIR='"$(VSDNANO)"' -DCMSNANO_DIR='"$(CURDIR)"'

evd: evd.cxx NanoProvider.h $(CLASS_CACHE) $(VSDNANO)/libVsdDict.so $(VSDNANO)/libFWDict.so $(EVD_VSDNANO_SRC)
	$(CXX) $(CPPFLAGS) -I$(VSDNANO) $(CXXFLAGS) $(CACHE_DIRS) -o $@ \
		evd.cxx \
		-L. $(EXE_RPATH) \
		-L$(VSDNANO) -Wl,-rpath,$(VSDNANO) \
		$(NO_AS_NEEDED) \
		-lCmsNanoAod \
		-lVsdDict \
		-lFWDict \
		-lEG -lGeom -lROOTWebDisplay -lROOTEve \
		$(shell root-config --libs)

serviceVSDMama: serviceVSDMama.cc NanoProvider.h $(CLASS_CACHE) $(VSDNANO)/libVsdDict.so $(VSDNANO)/libFWDict.so $(EVD_VSDNANO_SRC)
	$(CXX) $(CPPFLAGS) -I$(VSDNANO) $(CXXFLAGS) $(CACHE_DIRS) -o $@ \
		serviceVSDMama.cc \
		-L. $(EXE_RPATH) \
		-L$(VSDNANO) -Wl,-rpath,$(VSDNANO) \
		$(NO_AS_NEEDED) \
		-lCmsNanoAod \
		-lVsdDict \
		-lFWDict \
		-lEG -lGeom -lROOTWebDisplay -lROOTEve \
		$(shell root-config --libs)

nano-cache: nano-cache.cxx $(CLASS_CACHE)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(CACHE_DIRS) -o $@ \
		nano-cache.cxx \
		-L. $(EXE_RPATH) \
		-lCmsNanoAod \
		$(shell root-config --libs)

# remove the class cache; it is rebuilt as files are opened
cleancache:
	rm -rf nano-classes

display: evd
	./evd $(ROOTFILE) --fconfig $(CONFIG)


#=================================================================================
#========= print test ============================================================
#=================================================================================

TestPrint.o: TestPrint.cxx
	$(CXX) ${CPPFLAGS} ${CXXFLAGS} -c $<


libNanoClassesPrint.so: CmsNanoClasses.o CmsNanoClasses_dict.o libCmsNanoAod.so
	$(CXX) -shared $(SONAME) -o $@ \
	    CmsNanoClasses.o \
	    CmsNanoClasses_dict.o \
	    -L. $(EXE_RPATH) \
	    -lCmsNanoAod \
	    $(shell root-config --libs)

amtprint: TestPrint.o libNanoClassesPrint.so
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -o $@ \
	    TestPrint.o \
	    -L. $(EXE_RPATH) \
	    $(NO_AS_NEEDED) \
	    -lNanoClassesPrint \
	    $(AS_NEEDED) \
	    -lCmsNanoAod \
	    $(shell root-config --libs)

#===============================================================================

clean:
	rm -f .synth_config .gen_config
	rm -f EvdNanoClassesLinkDef.h
	rm -rf EvdGuiLinkDef.h
	rm -rf libCmsNanoAod.so CmsNanoAod_dict* CmsNanoAod.o
	rm -rf CmsNanoAod_cxx.d CmsNanoAod_cxx_ACLiC_dict_rdict.pcm CmsNanoAod_cxx.so
	rm -rf CmsNanoClasses.md5 CmsNanoClasses.hxx CmsNanoClasses.cxx CmsNanoClasses.o
	rm -f TestBootstrap.o TestPrint.o
	rm -f gen-classes
	rm -f CmsNanoClasses_dict.cxx CmsNanoClasses_dict.o CmsNanoClasses_dict_rdict.pcm
	rm -f EvdGui_dict.cxx EvdGui_dict.o EvdGui_dict_rdict.pcm
	rm -f libNanoClassesEvd.so
	rm -f libNanoClassesPrint.so
	rm -f evd amtprint serviceVSDMama nano-cache

cleanevd:
	rm -f CmsNanoClasses.md5 CmsNanoClasses.hxx CmsNanoClasses.cxx
	rm -f nanoClassGen
	rm -f libNanoClassesEvd.so
	rm -f evd