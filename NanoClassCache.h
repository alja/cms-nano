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
//     key-input.cxx  includes what is compiled, for the key (see below)
//     origin.txt     the file it was built for, when, and what the key covers
//     build.log      make's output
//     ready          written last, the entry is complete; or
//     failed         the build failed, see build.log; remove the entry to try again
//     last-used      touched by each session that loads it
//     pinned         kept by nano-cache --clean while its key is the current
//                    one, e.g. the layouts built in advance
//
// and loaded by every session that opens a file with that layout.
//
// key = md5 of what the library is built from, listed in origin.txt:
// - the generated sources and layout.txt, which come only from the file's
//   Events tree and the config (cmap.json)
// - what the compiler sees of the sources and of every header they, the proxy
//   builders and the dictionaries include (ROOT, VSDNano, cms-nano, system),
//   after the preprocessor (NanoLayout.mk key-input), with white space
//   squeezed: comments, indentation and headers that are not included do not
//   count
// - the compiler version and flags, NanoLayout.mk, the ROOT version and SYNTH
// so a ROOT commit or a cms-nano change gives new keys only if it changes what
// is compiled. On each file open the sources are written to a new
// nano-classes/.stage-<pid>-<n>/ to compute the key, about 0.3 s, and that
// directory becomes the entry if the cache has none for the key. Entries are
// never removed automatically, a layout stays valid however long it is not
// used; nano-cache --clean removes unused ones by hand.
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
   std::string m_dir;            // <cms-nano>/nano-classes
   int         m_stageCount = 0; // stage directories made by this process

   std::string m_loadedKey; // the layout whose classes this process has loaded

   // The files generated for a layout (nanolayout::WriteSources), in the key as written.
   static const std::vector<std::string> &Generated()
   {
      static const std::vector<std::string> files = {"layout.txt", "CmsNanoClasses.hxx", "CmsNanoClasses.cxx",
                                                     "EvdNanoClassesLinkDef.h", "EvdGuiLinkDef.h"};
      return files;
   }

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

   static std::string Tail(const std::string &s, size_t n)
   {
      return s.size() > n ? s.substr(s.size() - n) : s;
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

   // A directory for the sources of one key, removed when the object goes
   // away unless it became an entry (path cleared).
   struct Stage
   {
      std::string path;
      Stage() = default;
      Stage(const Stage &) = delete;
      Stage &operator=(const Stage &) = delete;
      ~Stage()
      {
         std::error_code ec;
         if (!path.empty())
            std::filesystem::remove_all(path, ec);
      }
   };

   bool NewStage(Stage &s, std::string &error)
   {
      namespace fs = std::filesystem;
      std::error_code ec;
      fs::create_directories(m_dir, ec);
      std::string path = m_dir + "/.stage-" + std::to_string(getpid()) + "-" + std::to_string(++m_stageCount);
      fs::remove_all(path, ec);
      fs::create_directories(path, ec);
      if (ec)
      {
         error = "can not create " + path + ": " + ec.message();
         return false;
      }
      s.path = path;
      return true;
   }

   // Copies the proxy builders and writes key-input.cxx next to the generated sources in dir.
   bool AddCompiled(const std::string &dir, std::string &error)
   {
      namespace fs = std::filesystem;
      std::error_code ec;
      fs::copy_file(m_cmsnanoDir + "/NanoProxyBuilders.h", dir + "/NanoProxyBuilders.h",
                    fs::copy_options::overwrite_existing, ec);
      if (ec)
      {
         error = "can not copy NanoProxyBuilders.h to " + dir + ": " + ec.message();
         return false;
      }
      std::ofstream o(dir + "/key-input.cxx");
      o << "// What the library of this layout is compiled from, for its key (NanoClassCache.h):\n"
           "// the headers the dictionaries include, as rootcling writes them, the classes and\n"
           "// the proxy builders.\n"
           "#define R__NO_DEPRECATION\n"
           "#include <cstddef>\n"
           "#include <cstdio>\n"
           "#include <cstdlib>\n"
           "#include <cstring>\n"
           "#include <cassert>\n"
           "#define G__DICTIONARY\n"
           "#include \"ROOT/RConfig.hxx\"\n"
           "#include \"TClass.h\"\n"
           "#include \"TDictAttributeMap.h\"\n"
           "#include \"TInterpreter.h\"\n"
           "#include \"TROOT.h\"\n"
           "#include \"TBuffer.h\"\n"
           "#include \"TMemberInspector.h\"\n"
           "#include \"TVirtualMutex.h\"\n"
           "#include \"TError.h\"\n"
           "#define G__ROOT\n"
           "#include \"RtypesImp.h\"\n"
           "#include \"TIsAProxy.h\"\n"
           "#include \"TFileMergeInfo.h\"\n"
           "#include <algorithm>\n"
           "#include \"TCollectionProxyInfo.h\"\n"
           "#include \"TDataMember.h\"\n"
           "#include \"CmsNanoClasses.cxx\"\n"
           "#include \"NanoProxyBuilders.h\"\n";
      if (!o)
      {
         error = "can not write " + dir + "/key-input.cxx";
         return false;
      }
      return true;
   }

   // Text without its layout: runs of white space as one space, no blank
   // lines, so that reindenting a header does not change a key.
   static std::string Squeeze(const std::string &s)
   {
      std::string out;
      out.reserve(s.size());
      bool space = false;
      for (char c : s)
      {
         if (c == '\n')
         {
            if (!out.empty() && out.back() != '\n')
               out += '\n';
            space = false;
         }
         else if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v')
            space = true;
         else
         {
            if (space && !out.empty() && out.back() != '\n')
               out += ' ';
            space = false;
            out += c;
         }
      }
      return out;
   }

   // The key of the sources in dir, and its parts, readable, for origin.txt.
   bool ComputeKey(const std::string &dir, std::string &key, std::string &parts, std::string &error)
   {
      std::string gen;
      for (const std::string &f : Generated())
         gen += f + "\n" + ReadFile(dir + "/" + f) + "\n";

      std::string out = dir + "/key-input.out";
      std::vector<std::string> args = {"make",
                                       "-s",
                                       "--no-print-directory",
                                       "-f",
                                       m_cmsnanoDir + "/NanoLayout.mk",
                                       "key-input",
                                       "SRC=" + dir,
                                       "CMSNANO=" + m_cmsnanoDir,
                                       "VSDNANO=" + m_vsdnanoDir,
                                       std::string("SYNTH=") + (m_synth ? "1" : "0")};
      int rc = Run(args, out);
      std::string pp = ReadFile(out);
      std::error_code ec;
      std::filesystem::remove(out, ec);
      if (rc != 0)
      {
         // stdout and stderr are in one file: the error lines, not the end of the output
         std::string errs, line;
         std::istringstream in(pp);
         while (std::getline(in, line) && errs.size() < 2000)
            if (line.find("rror") != std::string::npos)
               errs += line + "\n";
         error = "the preprocessor failed on the classes of this file (exit " + std::to_string(rc) + "):\n" + errs;
         return false;
      }
      std::string squeezed = Squeeze(pp);
      parts = "generated sources and layout.txt " + Md5(gen) + "\n" +
              "compiler input after the preprocessor, white space squeezed " + Md5(squeezed) + ", " +
              std::to_string(squeezed.size()) + " bytes, from\n   " + pp.substr(0, pp.find('\n')) +
              "\n" + "NanoLayout.mk " + Md5(ReadFile(m_cmsnanoDir + "/NanoLayout.mk")) + "\n" + "ROOT " +
              gROOT->GetVersion() + "\n" + "SYNTH " + (m_synth ? "1" : "0") + "\n";
      key = Md5(parts);
      return true;
   }

   // The sources of the file's layout in a new stage directory, and their key.
   bool StageLayout(nanoaod::Event &ev, const nanolayout::Layout &l, Stage &s, std::string &key,
                    std::string &parts, std::string &error)
   {
      return NewStage(s, error) && nanolayout::WriteSources(ev, l, s.path, error) && AddCompiled(s.path, error) &&
             ComputeKey(s.path, key, parts, error);
   }

   // The key the entry in dir would have now: of its generated sources, with
   // the current headers, proxy builders and ROOT.
   bool CurrentKeyOf(const std::string &dir, std::string &key, std::string &error)
   {
      namespace fs = std::filesystem;
      Stage s;
      if (!NewStage(s, error))
         return false;
      for (const std::string &f : Generated())
      {
         std::error_code ec;
         fs::copy_file(dir + "/" + f, s.path + "/" + f, ec);
         if (ec)
         {
            error = dir + " has no " + f;
            return false;
         }
      }
      std::string parts;
      return AddCompiled(s.path, error) && ComputeKey(s.path, key, parts, error);
   }

   // Makes the stage the entry dir of key and builds it there.
   bool Build(Stage &s, const std::string &key, const std::string &dir, const std::string &parts,
              const std::string &file, std::string &error)
   {
      namespace fs = std::filesystem;
      std::error_code ec;
      fs::remove_all(dir, ec);
      fs::rename(s.path, dir, ec);
      if (ec)
      {
         error = "can not rename " + s.path + " to " + dir + ": " + ec.message();
         return false;
      }
      s.path.clear();
      std::ofstream(dir + "/origin.txt") << "built for " << file << "\non " << Now() << " by pid " << getpid()
                                         << "\nkey = md5 of:\n"
                                         << parts;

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
         printf("%s\n", Tail(ReadFile(dir + "/build.log"), 3000).c_str());
         error = "Building the classes for this file failed, see " + dir + "/build.log.";
         return false;
      }
      Touch(dir + "/ready");
      printf("NanoClassCache: built %s in %.0f s\n", key.c_str(), sw.RealTime());
      return true;
   }

public:
   NanoClassCache(const std::string &cmsnanoDir, const std::string &vsdnanoDir, bool synth)
      : m_cmsnanoDir(cmsnanoDir), m_vsdnanoDir(vsdnanoDir), m_synth(synth), m_dir(cmsnanoDir + "/nano-classes")
   {
   }

   const std::string &Dir() const { return m_dir; }

   // Whether the entry in dir still has the key it would get now, that is,
   // whether a file with its layout would use it. Takes about 0.3 s.
   bool IsCurrent(const std::string &dir)
   {
      std::string key, error;
      return CurrentKeyOf(dir, key, error) && key == std::filesystem::path(dir).filename().string();
   }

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

      Stage s;
      std::string key, parts;
      if (!StageLayout(ev, l, s, key, parts, error))
         return false;
      std::string dir = m_dir + "/" + key;
      if (keyOut)
         *keyOut = key;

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
         else if (!Build(s, key, dir, parts, ev.GetFile()->GetName(), error))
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
      Stage s;
      std::string parts, error;
      if (!StageLayout(ev, l, s, key, parts, error))
         return "error: " + error;
      std::string dir = m_dir + "/" + key;
      if (Exists(dir + "/ready"))
         return ReadFile(dir + "/layout.txt") == l.text ? "ready" : "error: the entry has a different layout.txt";
      if (Exists(dir + "/failed"))
         return "failed";
      return Exists(dir) ? "incomplete" : "missing";
   }

   // Removes the entries not used for days, unless in use, or pinned and
   // current (IsCurrent; an entry that is not current is never used again),
   // and stage directories left by a process that died a day ago.
   void CleanOld(int days)
   {
      namespace fs = std::filesystem;
      std::error_code ec;
      if (!fs::is_directory(m_dir, ec))
         return;
      auto now = fs::file_time_type::clock::now();
      std::vector<std::string> old;
      for (auto &e : fs::directory_iterator(m_dir, ec))
      {
         if (!e.is_directory(ec))
            continue;
         std::string d = e.path().string();
         std::string name = e.path().filename().string();
         if (name[0] == '.')
         {
            if (name.compare(0, 7, ".stage-") == 0 && now - fs::last_write_time(d, ec) > std::chrono::hours(24))
               fs::remove_all(d, ec);
            continue;
         }
         if (Exists(d + "/pinned") && IsCurrent(d))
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
