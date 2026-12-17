// Builds, lists and checks the NanoAOD class cache (NanoClassCache.h).
//
//   nano-cache [--fconfig <config.json>] [--pin] <file> ...
//       builds the classes for each file's layout unless they are in the cache,
//       e.g. in advance for the common layouts; --pin keeps them from being
//       removed by --clean
//   nano-cache --check [--fconfig <config.json>] [--events <n>] <file>
//       loads the classes for the file and compares every member of every
//       collection, read through the generated class, with the file's leaf,
//       for the first n events (default 3)
//   nano-cache --status [--fconfig <config.json>] [--dump <dir>] <file> ...
//       for each file, without building: whether the cache has its layout
//       (ready, missing, failed, none = no collection of the config), the key
//       and the collections with their number of members; --dump writes each
//       layout to <dir>/<key>.txt, as layout.txt in the cache
//   nano-cache --list
//       the entries, their collections, and whether each is current: built
//       from what the headers and ROOT are now (about 0.3 s per entry)
//   nano-cache --clean <days>
//       removes the entries not used for that many days, unless pinned and current

#include "NanoClassCache.h"

#include "TClassTable.h"
#include "TInterpreter.h"

#include <algorithm>
#include <cmath>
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

static void Register(nanoaod::Event &ev, const nlohmann::json &config)
{
   for (const auto &c : config["collections"])
      if (!c.value("trigger", false))
         ev.RegisterMamaCollection(c["name"].get<std::string>());
}

static int Build(NanoClassCache &cache, const std::vector<std::string> &files, const nlohmann::json &config, bool pin)
{
   int failed = 0;
   for (auto &file : files)
   {
      printf("== %s\n", file.c_str());
      fflush(stdout);
      nanoaod::Event ev;
      Register(ev, config);
      std::string error, key;
      try
      {
         ev.OpenFile(file);
         if (!cache.Prepare(ev, config, false, pin, error, &key))
         {
            printf("   FAILED: %s\n", error.c_str());
            ++failed;
            continue;
         }
      }
      catch (std::exception &exc)
      {
         printf("   FAILED: %s\n", exc.what());
         ++failed;
         continue;
      }
      printf("   key %s%s\n", key.empty() ? "(none)" : key.c_str(), pin && !key.empty() ? ", pinned" : "");
   }
   return failed ? 1 : 0;
}

static int Status(NanoClassCache &cache, const std::vector<std::string> &files, const nlohmann::json &config,
                  const std::string &dumpDir)
{
   int bad = 0;
   for (auto &file : files)
   {
      nanoaod::Event ev;
      Register(ev, config);
      std::string state, key, colls;
      try
      {
         ev.OpenFile(file);
         state = cache.Status(ev, config, key);
         for (int c = 0; c < ev.GetNumColls(); ++c)
         {
            nanoaod::MamaCollection &mc = ev.RefColl(c);
            if (mc.is_present())
               colls += (colls.empty() ? "" : ", ") + mc.get_class_name() + " " +
                        std::to_string(mc.get_members().size());
         }
         if (!dumpDir.empty() && !key.empty())
         {
            nanolayout::Layout l = nanolayout::Describe(ev, config);
            std::ofstream(dumpDir + "/" + key + ".txt") << l.text;
         }
      }
      catch (std::exception &exc)
      {
         state = std::string("error: ") + exc.what();
      }
      bad += state.compare(0, 6, "error:") == 0;
      printf("%-8s %-32s %s | %s\n", state.c_str(), key.empty() ? "-" : key.c_str(), colls.c_str(), file.c_str());
      fflush(stdout);
   }
   return bad ? 1 : 0;
}

static int Check(NanoClassCache &cache, const std::string &file, const nlohmann::json &config, int nEvents)
{
   nanoaod::Event ev;
   Register(ev, config);
   std::string error, key;
   ev.OpenFile(file);
   if (!cache.Prepare(ev, config, true, false, error, &key))
   {
      printf("FAILED: %s\n", error.c_str());
      return 1;
   }
   ev.SetupCollections();
   printf("key %s\n", key.c_str());

   Long64_t n = std::min<Long64_t>(nEvents, ev.GetNumEvents());
   int bad = 0;
   for (int c = 0; c < ev.GetNumColls(); ++c)
   {
      nanoaod::MamaCollection &mc = ev.RefColl(c);
      const std::string &cn = mc.get_class_name();
      if (!mc.is_present())
      {
         printf("  %-10s not in this file\n", cn.c_str());
         continue;
      }
      if (!mc.is_exact())
      {
         printf("  %-10s the class does NOT match the file's members\n", cn.c_str());
         ++bad;
         continue;
      }

      // reads member k of an item through the generated accessor, compiled by cling
      const auto &members = mc.get_members();
      std::string fn = "nano_cache_check_" + cn;
      std::string code = "double " + fn + "(void *p, int k)\n{\n   const nanoaod::" + cn + " &i = *(const nanoaod::" +
                         cn + " *)p;\n   switch (k)\n   {\n";
      for (size_t k = 0; k < members.size(); ++k)
         code += "   case " + std::to_string(k) + ": return (double) i." + members[k].m_name + "();\n";
      code += "   }\n   return -1;\n}\n";
      // ProcessLine, as REve compiles the table and filter expressions: it parses the class's header on first
      // use, through the dictionary's <key>/CmsNanoClasses.hxx (Declare() would not)
      TInterpreter::EErrorCode err = TInterpreter::kNoError;
      gInterpreter->ProcessLine(code.c_str(), &err);
      if (err != TInterpreter::kNoError)
      {
         printf("  %-10s cling can not compile the accessors\n", cn.c_str());
         ++bad;
         continue;
      }
      auto read = (double (*)(void *, int))gInterpreter->Calc(("(long)&" + fn).c_str());
      if (!read)
      {
         printf("  %-10s no address for %s\n", cn.c_str(), fn.c_str());
         ++bad;
         continue;
      }

      long nItems = 0, nValues = 0, nBad = 0;
      for (Long64_t e = 0; e < n; ++e)
      {
         ev.GotoEvent(e);
         for (int it = 0; it < mc.get_n_entries(); ++it)
         {
            ++nItems;
            for (size_t k = 0; k < members.size(); ++k)
            {
               double a = read(mc.get_item(it), k);
               double b = members[k].m_leaf->GetValue(it);
               ++nValues;
               if (a == b || (std::isnan(a) && std::isnan(b)))
                  continue;
               if (nBad < 5)
                  printf("  %-10s event %lld item %d %s: class %g, leaf %s %g\n", cn.c_str(), e, it,
                         members[k].m_name.c_str(), a, members[k].m_leaf->GetName(), b);
               ++nBad;
            }
         }
      }
      bad += nBad > 0;
      printf("  %-10s %3zu members, %4ld items, %7ld values: %s\n", cn.c_str(), members.size(), nItems, nValues,
             nBad ? "MISMATCH" : "all equal to the leaves");
   }

   for (const auto &c : config["collections"])
   {
      if (c.value("trigger", false) || !c.contains("proxyBuilder"))
         continue;
      nanoaod::MamaCollection *mc = ev.FindColl(c["name"].get<std::string>());
      if (!mc || !mc->is_present())
         continue;
      std::string pb = c["proxyBuilder"].get<std::string>();
      bool ok = TClassTable::GetDict(pb.c_str()) != nullptr;
      printf("  proxy builder %s: %s\n", pb.c_str(), ok ? "compiled" : "NOT compiled");
      bad += !ok;
   }
   printf("%s\n", bad ? "CHECK FAILED" : "CHECK OK");
   return bad ? 1 : 0;
}

static int List(NanoClassCache &cache)
{
   namespace fs = std::filesystem;
   std::error_code ec;
   std::vector<fs::path> dirs;
   for (auto &e : fs::directory_iterator(cache.Dir(), ec))
      if (e.is_directory(ec) && e.path().filename().string()[0] != '.') // not the stage directories
         dirs.push_back(e.path());
   std::sort(dirs.begin(), dirs.end());
   for (auto &d : dirs)
   {
      std::string s = d.string();
      auto has = [&](const char *f) { return fs::exists(s + "/" + f, ec); };
      std::string state = has("ready") ? "ready" : has("failed") ? "FAILED" : "incomplete";
      if (!cache.IsCurrent(s))
         state += ", not current (a file with this layout would get a new key)";
      uintmax_t size = 0;
      for (auto &f : fs::directory_iterator(d, ec))
         if (f.is_regular_file(ec))
            size += f.file_size(ec);

      std::ifstream lay(s + "/layout.txt");
      std::string line, colls;
      int nmem = -1;
      auto flush = [&]() {
         if (nmem >= 0)
            colls += " " + std::to_string(nmem);
      };
      while (std::getline(lay, line))
      {
         if (line.compare(0, 11, "collection ") == 0)
         {
            flush();
            colls += (colls.empty() ? "" : ",") + std::string(" ") + line.substr(11);
            nmem = 0;
         }
         else if (line.compare(0, 7, "member ") == 0)
            ++nmem;
      }
      flush();

      std::ifstream org(s + "/origin.txt");
      std::string origin, when;
      std::getline(org, origin);
      std::getline(org, when);

      std::string used;
      if (has("last-used"))
      {
         auto t = fs::last_write_time(s + "/last-used", ec);
         auto st = std::chrono::system_clock::now() + (t - fs::file_time_type::clock::now());
         time_t tt = std::chrono::system_clock::to_time_t(st);
         char buf[32];
         strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", localtime(&tt));
         used = buf;
      }
      printf("%s  %s%s  %.1f MB  last used %s\n   %s\n   %s, %s\n", d.filename().c_str(), state.c_str(),
             has("pinned") ? ", pinned" : "", size / 1e6, used.c_str(), colls.c_str(), origin.c_str(), when.c_str());
   }
   return 0;
}

int main(int argc, char **argv)
{
   std::string configFile = std::string(CMSNANO_DIR) + "/cmap.json";
   bool pin = false, check = false, list = false, clean = false, status = false;
   int nEvents = 3, days = -1;
   std::string dumpDir;
   std::vector<std::string> files;
   for (int i = 1; i < argc; ++i)
   {
      std::string a = argv[i];
      if (a == "--fconfig" && i + 1 < argc)
         configFile = argv[++i];
      else if (a == "--pin")
         pin = true;
      else if (a == "--check")
         check = true;
      else if (a == "--events" && i + 1 < argc)
         nEvents = atoi(argv[++i]);
      else if (a == "--list")
         list = true;
      else if (a == "--status")
         status = true;
      else if (a == "--dump" && i + 1 < argc)
         dumpDir = argv[++i];
      else if (a == "--clean" && i + 1 < argc)
      {
         clean = true;
         days = atoi(argv[++i]);
      }
      else if (a.compare(0, 2, "--") == 0)
      {
         std::cerr << "Unknown option " << a << "\n";
         return 2;
      }
      else
         files.push_back(a);
   }

   NanoClassCache cache(CMSNANO_DIR, VSDNANO_DIR, kSynth);
   if (list)
      return List(cache);
   if (clean)
   {
      cache.CleanOld(days);
      return 0;
   }
   if (files.empty() || (check && files.size() != 1))
   {
      std::cerr << "Usage: " << argv[0] << " [--fconfig <config.json>] [--pin] <file> ...\n"
                << "       " << argv[0] << " --check [--fconfig <config.json>] [--events <n>] <file>\n"
                << "       " << argv[0] << " --status [--fconfig <config.json>] [--dump <dir>] <file> ...\n"
                << "       " << argv[0] << " --list\n"
                << "       " << argv[0] << " --clean <days>\n";
      return 2;
   }

   std::ifstream in(configFile);
   if (!in)
   {
      std::cerr << "Can not open " << configFile << "\n";
      return 2;
   }
   nlohmann::json config;
   in >> config;

   if (status)
      return Status(cache, files, config, dumpDir);
   return check ? Check(cache, files[0], config, nEvents) : Build(cache, files, config, pin);
}
