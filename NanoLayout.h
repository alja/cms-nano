#ifndef NanoLayout_h
#define NanoLayout_h

// The class layout of a NanoAOD file: for each collection of the config that
// the file has, its count leaf and its members (leaf names and types, in file
// order), and the proxy builders to compile for those classes. The classes
// generated for one file are used for another file only if its layout is the
// same, see NanoClassCache.h.
//
// Collection, member and type names go into generated C++ code, and a leaf name
// in a file can be any string, so they are checked here: plain identifiers and
// the basic leaf types only.

#include "CmsNanoAod.hxx"

#include "TLeaf.h"

#include <nlohmann/json.hpp>

#include <cstdio>
#include <regex>
#include <set>
#include <string>
#include <vector>

namespace nanolayout
{

inline bool IsIdentifier(const std::string &s)
{
   static const std::regex re("[A-Za-z_][A-Za-z0-9_]*");
   static const std::set<std::string> keywords = {
      "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool", "break", "case", "catch",
      "char", "char8_t", "char16_t", "char32_t", "class", "compl", "concept", "const", "consteval", "constexpr",
      "constinit", "const_cast", "continue", "co_await", "co_return", "co_yield", "decltype", "default", "delete",
      "do", "double", "dynamic_cast", "else", "enum", "explicit", "export", "extern", "false", "float", "for",
      "friend", "goto", "if", "inline", "int", "long", "mutable", "namespace", "new", "noexcept", "not", "not_eq",
      "nullptr", "operator", "or", "or_eq", "private", "protected", "public", "register", "reinterpret_cast",
      "requires", "return", "short", "signed", "sizeof", "static", "static_assert", "static_cast", "struct",
      "switch", "template", "this", "thread_local", "throw", "true", "try", "typedef", "typeid", "typename",
      "union", "unsigned", "using", "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq"};
   // names starting with __ or _<capital> are reserved
   bool reserved = s.size() > 1 && s[0] == '_' && (s[1] == '_' || (s[1] >= 'A' && s[1] <= 'Z'));
   return std::regex_match(s, re) && !reserved && !keywords.count(s);
}

// Types of the leaves a generated class can read (TLeaf::GetTypeName()).
inline bool IsLeafType(const std::string &t)
{
   static const std::set<std::string> types = {"Bool_t",   "Char_t",    "UChar_t", "Short_t",  "UShort_t",
                                                "Int_t",    "UInt_t",    "Long_t",  "ULong_t",  "Long64_t",
                                                "ULong64_t", "Float_t",  "Double_t", "Float16_t", "Double32_t"};
   return types.count(t) > 0;
}

// Names in namespace nanoaod that a generated class must not take.
inline bool IsReservedClassName(const std::string &s)
{
   static const std::set<std::string> names = {"DataMember", "SchemaEntry", "MamaCollection", "Event",
                                               "SetterUpper", "EtaToTheta",  "cand_detail"};
   static const std::string pb = "ProxyBuilder";
   bool builder = s.size() >= pb.size() && s.compare(s.size() - pb.size(), pb.size(), pb) == 0;
   return names.count(s) || builder;
}

struct Layout
{
   std::string              text;          // the layout, written to layout.txt
   int                      n_classes = 0; // collections of the config the file has
   std::vector<std::string> builders;      // proxy builders to compile, e.g. nanoaod::JetProxyBuilder<nanoaod::Jet>
   std::string              error;         // why no classes can be generated for this file
};

// The layout of the file ev has opened (nanoaod::Event::OpenFile).
inline Layout Describe(nanoaod::Event &ev, const nlohmann::json &config)
{
   Layout l;
   std::string t = "# cms-nano class layout 1: per collection its count leaf and members (name, type) in file "
                   "order, then the proxy builders\n";
   std::set<std::string> classes;
   for (int i = 0; i < ev.GetNumColls(); ++i)
   {
      nanoaod::MamaCollection &mc = ev.RefColl(i);
      if (!mc.is_present())
         continue;
      const std::string &cn = mc.get_class_name();
      if (!IsIdentifier(cn) || IsReservedClassName(cn))
      {
         l.error = "the collection name '" + cn + "' in the config can not be a C++ class name";
         return l;
      }
      t += "collection " + cn + "\n";
      if (TLeaf *c = mc.get_count_leaf())
         t += std::string("count ") + c->GetName() + " " + c->GetTypeName() + "\n";
      for (auto &m : mc.get_members())
      {
         if (!IsIdentifier(m.m_name) || m.m_name == cn || m.m_name == "m_mama" || m.m_name == "m_seq_idx")
         {
            l.error = std::string("leaf ") + m.m_leaf->GetName() + ": '" + m.m_name + "' can not be a member of class " + cn;
            return l;
         }
         if (!IsLeafType(m.get_type()))
         {
            l.error = std::string("leaf ") + m.m_leaf->GetName() + " has type " + m.get_type() +
                      ", which a generated class can not read";
            return l;
         }
         t += "member " + m.m_name + " " + m.get_type() + "\n";
      }
      classes.insert(cn);
      ++l.n_classes;
   }

   static const std::regex pb_re("nanoaod::([A-Za-z_][A-Za-z0-9_]*)<nanoaod::([A-Za-z_][A-Za-z0-9_]*)>");
   for (const auto &c : config["collections"])
   {
      if (c.value("trigger", false) || !c.contains("proxyBuilder"))
         continue;
      std::string name = c["name"].get<std::string>();
      std::string pb = c["proxyBuilder"].get<std::string>();
      if (!classes.count(name))
         continue;
      std::smatch m;
      if (!std::regex_match(pb, m, pb_re) || !classes.count(m[2].str()))
      {
         printf("Collection %s: proxy builder %s is not compiled, it must be nanoaod::<builder><nanoaod::<collection "
                "in this file>>.\n", name.c_str(), pb.c_str());
         continue;
      }
      t += "builder " + name + " " + pb + "\n";
      bool seen = false;
      for (auto &b : l.builders)
         seen = seen || b == pb;
      if (!seen)
         l.builders.push_back(pb);
   }
   l.text = t;
   return l;
}

// Writes the generated classes, both LinkDefs and layout.txt into dir.
inline bool WriteSources(nanoaod::Event &ev, const Layout &l, const std::string &dir, std::string &error)
{
   ev.WriteClassSources(dir);

   FILE *fp = fopen((dir + "/EvdGuiLinkDef.h").c_str(), "w");
   if (!fp)
   {
      error = "can not write " + dir + "/EvdGuiLinkDef.h";
      return false;
   }
   for (auto &b : l.builders)
      fprintf(fp, "#pragma link C++ class %s-!;\n", b.c_str());
   fclose(fp);

   fp = fopen((dir + "/layout.txt").c_str(), "w");
   if (!fp)
   {
      error = "can not write " + dir + "/layout.txt";
      return false;
   }
   fputs(l.text.c_str(), fp);
   fclose(fp);
   return true;
}

} // namespace nanolayout

#endif
