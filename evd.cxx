#include "NanoProvider.h"
#include "NanoClassCache.h"

// event display from VSDNano: scenes, views, managers and GUI
#include "evd_main.cc"

#include "TApplication.h"
#include "TEnv.h"
#include "TRint.h"

#include <fstream>
#include <iostream>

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

int main(int argc, char **argv)
{
   const char *rootFile = nullptr;
   const char *configFile = "cmap.json";  // default
   bool rint = false;                     // ROOT prompt in the terminal

   if (argc > 1)
      rootFile = argv[1];
   else
   {
      std::cerr << "Usage: " << argv[0]
                << " <root-file> [--fconfig <config.json>] [--rint]\n"
                << "  --rint   run with a ROOT prompt (TRint) in the terminal\n";
      return 1;
   }

   // parse options
   for (int i = 2; i < argc; ++i)
   {
      std::string arg = argv[i];

      if (arg == "--fconfig")
      {
         if (i + 1 >= argc)
         {
            std::cerr << "--fconfig requires a file name\n";
            return 1;
         }
         configFile = argv[++i];
      }
      else if (arg == "--rint")
      {
         rint = true;
      }
      else
      {
         std::cerr << "Unknown option: " << arg << "\n";
         return 1;
      }
   }

   std::ifstream in(configFile);
   if (!in)
   {
      std::cerr << "Failed to open config file: " << configFile << "\n";
      return 1;
   }

   nlohmann::json j;
   in >> j;

   // TApplication writes argv[argc] = nullptr, so leave room for the terminator
   const char *dummyArgvArray[] = {argv[0], nullptr};
   char **dummyArgv = const_cast<char **>(dummyArgvArray);

   int dummyArgc = 1;
   TApplication *app = rint ? new TRint("evd", &dummyArgc, dummyArgv)
                            : new TApplication("evd", &dummyArgc, dummyArgv);

   gEnv->SetValue("WebGui.HttpMaxAge", 0);
   gEnv->SetValue("WebGui.HttpPort", 9092);

   // the classes generated for the file's layout, built the first time
   NanoClassCache cache(CMSNANO_DIR, VSDNANO_DIR, kSynth);
   NanoProvider *prov = nullptr;
   try
   {
      prov = new NanoProvider(rootFile, j, [&j, &cache](nanoaod::Event &ev, std::string &err) {
         return cache.Prepare(ev, j, true, false, err);
      });
   }
   catch (std::exception &exc)
   {
      std::cerr << exc.what() << "\n";
      return 1;
   }

   // ui5/ and data/ come from VSDNano
   evd_run(prov, VSDNANO_DIR);

   app->Run();

   return 0;
}
