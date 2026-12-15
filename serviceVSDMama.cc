// Event display service for NanoAOD files read through the generated classes
// (nanoaod::MamaCollection), see FWService.h in VSDNano.
//
// A "load" request needs:
//   { "action": "load", "file": "<NanoAOD file>", "config": "<config.json>",
//     "user": "...", "logdir": "...", "logdirurl": "..." }
// "config" is the path of a collection config like cmap.json, or the config
// itself as a JSON object. It is optional: when missing or empty, cmap.json is
// used. A relative path is taken from the cms-nano directory (CMSNANO_DIR).
// Collections that are not in the file, or have no class in
// libNanoClassesEvd.so, are left out (see the session log).

#include "NanoProvider.h"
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

static const char *kDefaultConfig = "cmap.json";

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

      return new NanoProvider(dataPath, config);
   }

   std::string EvdBaseDir() override { return VSDNANO_DIR; }
};

// A session's first expression for cling (REve's tooltip, filter and table
// expressions, see REveDataColumn::GetFunctionExpressionString) makes cling
// parse the headers of the NanoAOD classes, about 9 s. Do it once here, before
// the service forks its sessions: each session inherits the parsed headers.
// The classes are the same for every file (generated at build time), so this
// helps every sample.
static void WarmUpInterpreter()
{
   std::string configPath = std::string(CMSNANO_DIR) + "/" + kDefaultConfig;
   nlohmann::json config;
   try
   {
      std::ifstream in(configPath);
      in >> config;
   }
   catch (std::exception &exc)
   {
      printf("WarmUpInterpreter: can not read %s: %s\n", configPath.c_str(), exc.what());
      return;
   }
   if (!config.contains("collections"))
      return;

   TStopwatch sw;
   int n = 0;
   for (auto &c : config["collections"])
   {
      std::string pb = c.value("proxyBuilder", "");
      auto lt = pb.find('<'), gt = pb.rfind('>');
      if (lt == std::string::npos || gt == std::string::npos || gt < lt)
         continue;
      std::string cls = pb.substr(lt + 1, gt - lt - 1);
      if (!TClass::GetClass(cls.c_str()) || !TClass::GetClass(pb.c_str()))
         continue;
      for (const char *rtyp : {"double", "bool"})
      {
         std::string line = "{ std::function<" + std::string(rtyp) + "(" + cls + "*)> f = [](" + cls +
                            "* p){const " + cls + " &i=*p; return (" + rtyp + ") sizeof(i); }; }";
         TInterpreter::EErrorCode err = TInterpreter::kNoError;
         gInterpreter->ProcessLine(line.c_str(), &err);
         if (err != TInterpreter::kNoError)
            printf("WarmUpInterpreter: error %d for %s\n", (int)err, line.c_str());
      }
      ++n;
   }
   printf("WarmUpInterpreter: %d collection classes in %.1f s\n", n, sw.RealTime());
   fflush(stdout); // else each forked session writes it to the service log again
}

int main(int argc, char *argv[])
{
   MamaService service;
   WarmUpInterpreter();
   return service.Main(argc, argv);
}
