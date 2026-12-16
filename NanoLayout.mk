# Builds the classes of one NanoAOD layout, an entry of the class cache (see
# NanoClassCache.h), which runs it as
#
#   make -C <cms-nano>/nano-classes -f <cms-nano>/NanoLayout.mk KEY=<key> \
#        CMSNANO=<cms-nano> VSDNANO=<VSDNano> SYNTH=<0|1>
#
# after writing <key>/CmsNanoClasses.hxx/.cxx, both LinkDefs and a copy of
# NanoProxyBuilders.h. rootcling runs here, in nano-classes/, so the
# dictionaries name their headers <key>/...: a session parses the headers of
# the layout it has loaded, never another file of the same name.

ifndef KEY
  $(error KEY is not set)
endif

K        := $(KEY)
SYNTH    ?= 1
SYNTHGEN ?= $(CMSNANO)/syntGen
ifeq ($(SYNTH),1)
  SYNTH_FLAGS  = -DCMSNANO_SYNTH -I$(SYNTHGEN)
  SYNTH_LDLIBS = -L$(SYNTHGEN) -Wl,-rpath,$(SYNTHGEN) -lSynthJetGen
endif

CPPFLAGS := -I$(shell root-config --incdir) -I$(CMSNANO) -I$(VSDNANO) $(SYNTH_FLAGS)
CXXFLAGS := -O0 -g -fPIC $(shell root-config --auxcflags)

all: $(K)/libNanoClassesEvd.so

$(K)/CmsNanoClasses_dict.cxx: $(K)/CmsNanoClasses.hxx $(K)/EvdNanoClassesLinkDef.h
	rootcling -f $@ -I$(CMSNANO) $(CURDIR)/$(K)/CmsNanoClasses.hxx $(K)/EvdNanoClassesLinkDef.h

$(K)/EvdGui_dict.cxx: $(K)/NanoProxyBuilders.h $(K)/CmsNanoClasses.hxx $(K)/EvdGuiLinkDef.h
	rootcling -f $@ -I$(CMSNANO) -I$(VSDNANO) $(SYNTH_FLAGS) $(CURDIR)/$(K)/NanoProxyBuilders.h $(K)/EvdGuiLinkDef.h

$(K)/%.o: $(K)/%.cxx
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

$(K)/libNanoClassesEvd.so: $(K)/CmsNanoClasses.o $(K)/CmsNanoClasses_dict.o $(K)/EvdGui_dict.o
	$(CXX) -shared -o $@ $^ \
		-L$(CMSNANO) -Wl,-rpath,$(CMSNANO) -lCmsNanoAod \
		$(SYNTH_LDLIBS) \
		-lEG -lGeom -lROOTWebDisplay -lROOTEve \
		$(shell root-config --libs)
	rm -f $^

.PHONY: all
