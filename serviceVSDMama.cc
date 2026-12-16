// Event display service for NanoAOD files read through the generated classes
// (nanoaod::MamaCollection), see FWService.h in VSDNano.
//
// A "load" request needs:
//   { "action": "load", "file": "<NanoAOD file>", "config": "<config.json>",
//     "user": "...", "logdir": "...", "logdirurl": "..." }
// "config" is the path of a collection config like cmap.json, or the config
// itself as a JSON object. It is optional: when missing or empty, cmap.json is
// used. A relative path is taken from the cms-nano directory (CMSNANO_DIR).
// Each session loads the classes generated for its file's layout from the
// class cache, building them the first time (NanoClassCache.h). Collections
// that are not in the file are left out (see the session log).

#include "NanoProvider.h"
#include "NanoClassCache.h"
#include "FWService.h"

#include "TClass.h"
#include "TInterpreter.h"
#include "TStopwatch.h"

#ifndef VSDNANO_DIR
#define VSDNANO_DIR "."
#endif

#ifndef CMSNANO_DIR
#define CMSNANO_DIR "."
#endif

#ifdef CMSNANO_SYNTH
static const bool kSynth = true;
#else
static const bool kSynth = false;
#endif

static const char *kDefaultConfig = "cmap.json";

// Days a class cache entry is kept after it was last used, unless pinned.
static const int kCacheDays = 30;

static NanoClassCache *g_classCache = nullptr;

class MamaService : public FWService
{
public:
   MamaService() : FWService("serviceVSDMama", 5556) {}

protected:
   std::string DataFormat(TFile *file) override
   {
      if (!file)
         return "invalid";
      return file->Get("Events") ? "nanoaod" : "invalid";
   }

   FWProvider *CreateProvider(const nlohmann::json &req, std::string &error) override
   {
      // at() throws for a missing key, operator[] on a const json aborts
      std::string dataPath = req.at("file").get<std::string>();
      printf("dataPath = %s \n", dataPath.c_str());

      nlohmann::json config;
      if (req.contains("config") && req["config"].is_object())
      {
         config = req["config"];
      }
      else
      {
         std::string configPath;
         if (req.contains("config") && !req["config"].is_null())
            configPath = req["config"].get<std::string>();
         if (configPath.empty())
            configPath = kDefaultConfig;
         if (configPath[0] != '/')
            configPath = std::string(CMSNANO_DIR) + "/" + configPath;
         printf("configPath = %s \n", configPath.c_str());
         std::ifstream in(configPath);
         if (!in)
         {
            error = "Can not open config file " + configPath + ".";
            return nullptr;
         }
         in >> config;
      }

      std::unique_ptr<TFile> f(TFile::Open(dataPath.c_str()));
      if (!f || !f->Get("Events"))
      {
         error = "Can not open file " + dataPath + " or it has no Events tree.";
         return nullptr;
      }

      return new NanoProvider(dataPath, config, [&config](nanoaod::Event &ev, std::string &err) {
         return g_classCache->Prepare(ev, config, true, false, err);
      });
   }

   std::string EvdBaseDir() override { return VSDNANO_DIR; }
};

// A session's first expression for cling (REve's tooltip, filter and table
// expressions, see REveDataColumn::GetFunctionExpressionString) makes cling
// parse the headers of the NanoAOD classes and their proxy builders, about
// 9 s. Most of that is the headers every layout shares: what
// NanoProxyBuilders.h includes (REve, VSDNano, ...) but the generated
// CmsNanoClasses.hxx. Parse those once here, before the service forks its
// sessions: each session inherits them and parses only its own layout's
// classes and proxy builders.
static void WarmUpInterpreter()
{
   TStopwatch sw;
   std::string code;
#ifdef CMSNANO_SYNTH
   code += "#ifndef CMSNANO_SYNTH\n#define CMSNANO_SYNTH 1\n#endif\n";
#endif
   code += "#include \"TClass.h\"\n#include \"CmsNanoAod.hxx\"\n";
   std::ifstream in(std::string(CMSNANO_DIR) + "/NanoProxyBuilders.h");
   std::string line;
   while (std::getline(in, line))
   {
      if (line.compare(0, 8, "#include") != 0 || line.find("CmsNanoClasses") != std::string::npos)
         continue;
      if (!kSynth && line.find("Synth") != std::string::npos)
         continue;
      code += line + "\n";
   }

   gInterpreter->AddIncludePath(VSDNANO_DIR);
   gInterpreter->AddIncludePath(CMSNANO_DIR);
   if (kSynth)
      gInterpreter->AddIncludePath(CMSNANO_DIR "/syntGen");
   bool ok = gInterpreter->Declare(code.c_str());
   TInterpreter::EErrorCode err = TInterpreter::kNoError;
   gInterpreter->ProcessLine(
      "{ std::function<double(TParticle*)> f = [](TParticle* p){const TParticle &i=*p; return (double) i.Pt(); }; }",
      &err);
   printf("WarmUpInterpreter: shared headers %s, %.1f s\n", ok && err == TInterpreter::kNoError ? "parsed" : "FAILED",
          sw.RealTime());
   fflush(stdout); // else each forked session writes it to the service log again
}

int main(int argc, char *argv[])
{
   MamaService service;
   NanoClassCache cache(CMSNANO_DIR, VSDNANO_DIR, kSynth);
   g_classCache = &cache;
   printf("NanoAOD class cache: %s\n", cache.Dir().c_str());
   cache.CleanOld(kCacheDays);
   WarmUpInterpreter();
   return service.Main(argc, argv);
}
