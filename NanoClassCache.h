#ifndef NanoClassCache_h
#define NanoClassCache_h

// Cache of the NanoAOD classes, one entry per class layout (NanoLayout.h).
//
// NanoAOD files differ in the members of a collection: Jet has 68 members in
// a standard NanoAOD, 104 in JMENano and 299 in BTVNano, and gen-matching
// members only in MC. The Table view and the filter expressions use the
// members, so the classes must be generated from the file that is shown. They
// are built the first time a layout is seen (about a minute), into
//
//   <cms-nano>/nano-classes/<key>/
//     CmsNanoClasses.hxx/.cxx       the classes
//     EvdNanoClassesLinkDef.h       their dictionary
//     NanoProxyBuilders.h           copy of the proxy builders,
//     EvdGuiLinkDef.h               instantiated for these classes
//     libNanoClassesEvd.so, *_rdict.pcm, *_dict.cxx   built by NanoLayout.mk
//     layout.txt     the layout: a file with this key must have exactly this layout
//     origin.txt     the file it was built for, when, and what else the key covers
//     build.log      make's output
//     ready          written last, the entry is complete; or
//     failed         the build failed, see build.log; remove the entry to try again
//     last-used      touched by each session that loads it
//     build-id       md5 of what the key covers besides the layout (origin.txt)
//     pinned         kept by nano-cache --clean while this build is the same,
//                    e.g. the layouts built in advance
//
// and loaded by every session that opens a file with that layout.
// key = md5 of layout.txt and of this build: the cms-nano headers the library
// is compiled from, NanoLayout.mk, VSDNano's FWDataCollection.h, the ROOT
// version and SYNTH. Changing one of those gives new keys. Entries are never
// removed automatically, a layout stays valid however long it is not used;
// nano-cache --clean removes unused ones by hand.
//
// The dictionaries name their headers <key>/CmsNanoClasses.hxx and
// <key>/NanoProxyBuilders.h (rootcling runs in nano-classes/), and the copy of
// NanoProxyBuilders.h includes the CmsNanoClasses.hxx next to it, so cling
// parses the classes of the loaded layout, never another file of that name.

#include "NanoLayout.h"

#include "TFile.h"
#include "TMD5.h"
#include "TROOT.h"
#include "TStopwatch.h"
#include "TSystem.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utime.h>

class NanoClassCache
{
   std::string m_cmsnanoDir;
   std::string m_vsdnanoDir;
   bool        m_synth;
   std::string m_dir;      // <cms-nano>/nano-classes
   std::string m_buildId;  // what the key covers besides the layout, readable

   std::string m_loadedKey; // the layout whose classes this process has loaded

   static std::string ReadFile(const std::string &path)
   {
      std::ifstream in(path, std::ios::binary);
      std::stringstream ss;
      ss << in.rdbuf();
      return ss.str();
   }

   static std::string Md5(const std::string &s)
   {
      TMD5 md5;
      md5.Update((const UChar_t *)s.data(), s.size());
      md5.Final();
      return md5.AsString();
   }

   static bool Exists(const std::string &path)
   {
      std::error_code ec;
      return std::filesystem::exists(path, ec);
   }

   static void Touch(const std::string &path)
   {
      if (!Exists(path))
         std::ofstream(path).close();
      utime(path.c_str(), nullptr);
   }

   static std::string Now()
   {
      time_t t = time(nullptr);
      char buf[64];
      strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", localtime(&t));
      return buf;
   }

   // Runs args (no shell) with stdout and stderr to log, returns the exit code.
   static int Run(const std::vector<std::string> &args, const std::string &log)
   {
      fflush(stdout);
      fflush(stderr);
      pid_t pid = fork();
      if (pid < 0)
         return -1;
      if (pid == 0)
      {
         int fd = open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
         if (fd >= 0)
         {
            dup2(fd, 1);
            dup2(fd, 2);
            close(fd);
         }
         std::vector<char *> argv;
         for (auto &a : args)
            argv.push_back(const_cast<char *>(a.c_str()));
         argv.push_back(nullptr);
         execvp(argv[0], argv.data());
         _exit(127);
      }
      int status = 0;
      while (waitpid(pid, &status, 0) < 0)
         if (errno != EINTR)
            return -1;
      return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
   }

   // An exclusive lock on the entry key, released when the object goes away.
   struct Lock
   {
      int fd = -1;
      Lock(const std::string &path, const char *waitMsg)
      {
         fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
         if (fd < 0)
            return;
         if (flock(fd, LOCK_EX | LOCK_NB) != 0)
         {
            if (waitMsg)
               printf("%s\n", waitMsg);
            fflush(stdout);
            flock(fd, LOCK_EX);
         }
      }
      bool TryOnly(const std::string &path)
      {
         fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
         return fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) == 0;
      }
      Lock() = default;
      ~Lock()
      {
         if (fd >= 0)
            close(fd);
      }
   };

   bool Build(nanoaod::Event &ev, const nanolayout::Layout &l, const std::string &key, const std::string &dir,
              std::string &error)
   {
      namespace fs = std::filesystem;
      std::error_code ec;
      fs::remove_all(dir, ec);
      fs::create_directories(dir, ec);
      if (ec)
      {
         error = "can not create " + dir + ": " + ec.message();
         return false;
      }
      if (!nanolayout::WriteSources(ev, l, dir, error))
         return false;
      fs::copy_file(m_cmsnanoDir + "/NanoProxyBuilders.h", dir + "/NanoProxyBuilders.h", ec);
      if (ec)
      {
         error = "can not copy NanoProxyBuilders.h to " + dir + ": " + ec.message();
         return false;
      }
      {
         std::ofstream o(dir + "/origin.txt");
         o << "built for " << ev.GetFile()->GetName() << "\non " << Now() << " by pid " << getpid()
           << "\nkey = md5 of layout.txt and of this build:\n"
           << m_buildId;
         std::ofstream(dir + "/build-id") << BuildIdMd5();
      }

      printf("NanoClassCache: building the classes for the layout of this file, the first file with it: about a "
             "minute ...\n");
      TStopwatch sw;
      std::vector<std::string> args = {"make",
                                       "-C",
                                       m_dir,
                                       "-f",
                                       m_cmsnanoDir + "/NanoLayout.mk",
                                       "-j3",
                                       "KEY=" + key,
                                       "CMSNANO=" + m_cmsnanoDir,
                                       "VSDNANO=" + m_vsdnanoDir,
                                       std::string("SYNTH=") + (m_synth ? "1" : "0")};
      int rc = Run(args, dir + "/build.log");
      if (rc != 0)
      {
         Touch(dir + "/failed");
         printf("NanoClassCache: the build failed (exit %d), the end of %s/build.log:\n", rc, dir.c_str());
         std::string log = ReadFile(dir + "/build.log");
         size_t from = log.size() > 3000 ? log.size() - 3000 : 0;
         printf("%s\n", log.substr(from).c_str());
         error = "Building the classes for this file failed, see " + dir + "/build.log.";
         return false;
      }
      Touch(dir + "/ready");
      printf("NanoClassCache: built %s in %.0f s\n", key.c_str(), sw.RealTime());
      return true;
   }

   // What a key covers besides the layout, read each time: the files can change while a service runs.
   void UpdateBuildId()
   {
      std::string id = std::string("ROOT ") + gROOT->GetVersion() + " " + gROOT->GetGitCommit() + "\nSYNTH " +
                       (m_synth ? "1" : "0") + "\n";
      for (const std::string &f : {m_cmsnanoDir + "/CmsNanoAod.hxx", m_cmsnanoDir + "/NanoLayout.h",
                                   m_cmsnanoDir + "/NanoLayout.mk", m_cmsnanoDir + "/NanoProxyBuilders.h",
                                   m_cmsnanoDir + "/SynthTracks.h", m_vsdnanoDir + "/FWDataCollection.h"})
         id += Md5(ReadFile(f)) + " " + f + "\n";
      m_buildId = id;
   }

public:
   NanoClassCache(const std::string &cmsnanoDir, const std::string &vsdnanoDir, bool synth)
      : m_cmsnanoDir(cmsnanoDir), m_vsdnanoDir(vsdnanoDir), m_synth(synth), m_dir(cmsnanoDir + "/nano-classes")
   {
      UpdateBuildId();
   }

   const std::string &Dir() const { return m_dir; }

   // md5 of what a key covers besides the layout; an entry's build-id file
   std::string BuildIdMd5() const { return Md5(m_buildId); }

   // Call after ev.OpenFile(). Builds the classes of the file's layout unless
   // they are in the cache, and with load, loads them (one layout per process).
   // Returns false with a message in error if the file can not be shown.
   bool Prepare(nanoaod::Event &ev, const nlohmann::json &config, bool load, bool pin, std::string &error,
                std::string *keyOut = nullptr)
   {
      nanolayout::Layout l = nanolayout::Describe(ev, config);
      if (!l.error.empty())
      {
         error = "This file can not be shown: " + l.error + ".";
         return false;
      }
      if (l.n_classes == 0)
      {
         printf("NanoClassCache: this file has none of the collections in the config, no classes to load.\n");
         return true;
      }

      UpdateBuildId();
      std::string key = Md5(m_buildId + l.text);
      std::string dir = m_dir + "/" + key;
      if (keyOut)
         *keyOut = key;

      std::error_code ec;
      std::filesystem::create_directories(m_dir, ec);
      {
         Lock lock(m_dir + "/" + key + ".lock",
                   "NanoClassCache: another session is building the classes for this layout, waiting for it ...");
         if (lock.fd < 0)
         {
            error = "can not create the lock file in " + m_dir + ": " + strerror(errno);
            return false;
         }
         if (Exists(dir + "/ready"))
         {
            if (ReadFile(dir + "/layout.txt") != l.text)
            {
               error = "The class cache entry " + dir + " has a different layout than this file.";
               return false;
            }
            printf("NanoClassCache: classes for this layout are in %s\n", dir.c_str());
         }
         else if (Exists(dir + "/failed"))
         {
            error = "Building the classes for this file's layout failed before, see " + dir +
                    "/build.log; remove that directory to try again.";
            return false;
         }
         else if (!Build(ev, l, key, dir, error))
         {
            return false;
         }
         Touch(dir + "/last-used");
         if (pin)
            Touch(dir + "/pinned");
      }

      if (!load)
         return true;
      if (!m_loadedKey.empty())
      {
         if (m_loadedKey == key)
            return true;
         error = "the classes of another layout are loaded in this process";
         return false;
      }
      std::string lib = dir + "/libNanoClassesEvd.so";
      nanoaod::Event::s_setup_mama_for_type = nullptr;
      int rc = gSystem->Load(lib.c_str());
      if (rc < 0 || !nanoaod::Event::s_setup_mama_for_type)
      {
         error = "Can not load " + lib + " (" + std::to_string(rc) + ").";
         return false;
      }
      m_loadedKey = key;
      return true;
   }

   // Without building or loading anything: the key of the file's layout (call
   // after ev.OpenFile()) and what the cache has for it: "ready", "failed",
   // "incomplete", "missing", "none" (no collection of the config in the
   // file, nothing to build) or "error: ..." (the file can not be shown).
   std::string Status(nanoaod::Event &ev, const nlohmann::json &config, std::string &key)
   {
      nanolayout::Layout l = nanolayout::Describe(ev, config);
      if (!l.error.empty())
         return "error: " + l.error;
      if (l.n_classes == 0)
         return "none";
      UpdateBuildId();
      key = Md5(m_buildId + l.text);
      std::string dir = m_dir + "/" + key;
      if (Exists(dir + "/ready"))
         return ReadFile(dir + "/layout.txt") == l.text ? "ready" : "error: the entry has a different layout.txt";
      if (Exists(dir + "/failed"))
         return "failed";
      return Exists(dir) ? "incomplete" : "missing";
   }

   // Removes the entries not used for days, unless in use, or pinned and of
   // this build (an entry of an earlier build is never used again).
   void CleanOld(int days)
   {
      namespace fs = std::filesystem;
      std::error_code ec;
      if (!fs::is_directory(m_dir, ec))
         return;
      UpdateBuildId();
      auto now = fs::file_time_type::clock::now();
      std::vector<std::string> old;
      for (auto &e : fs::directory_iterator(m_dir, ec))
      {
         if (!e.is_directory(ec))
            continue;
         std::string d = e.path().string();
         if (Exists(d + "/pinned") && ReadFile(d + "/build-id") == BuildIdMd5())
            continue;
         std::string stamp = Exists(d + "/last-used") ? d + "/last-used" : d;
         auto t = fs::last_write_time(stamp, ec);
         if (ec || now - t < std::chrono::hours(24) * days)
            continue;
         old.push_back(d);
      }
      for (auto &d : old)
      {
         Lock lock;
         if (!lock.TryOnly(d + ".lock"))
            continue;
         fs::remove_all(d, ec);
         printf("NanoClassCache: removed %s, not used for %d days\n", d.c_str(), days);
      }
   }
};

#endif
