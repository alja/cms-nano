#ifndef NanoProvider_h
#define NanoProvider_h

#include "FWProvider.h"
#include "CmsNanoAod.hxx"

#include "TClass.h"
#include "TFile.h"
#include "TLeaf.h"
#include "TTree.h"
#include <ROOT/REveTableInfo.hxx>

#include <nlohmann/json.hpp>

#include <chrono>
#include <memory>

// FWProvider for NanoAOD files read through the generated classes.
// The collections come from the config (cmap.json):
//   { "name": "Jet", "proxyBuilder": "nanoaod::JetProxyBuilder<nanoaod::Jet>",
//     "color": 632, "filter": "i.pt() > 20", "var": [ ... ] }
// "proxyBuilder", "color", "filter" and "var" are optional. Collections that
// are not in the data file, or have no compiled-in class, are left out.
// An entry with "trigger": true, e.g. { "name": "HLT", "trigger": true }, is
// not a collection: its <name>_* branches are read as trigger bits.

class NanoProvider : public FWProvider
{
   nanoaod::Event m_event;
   nlohmann::json m_config;
   std::string    m_title;

   // leaves for the event id, null if the file does not have them
   TLeaf *m_runLeaf{nullptr};
   TLeaf *m_lumiLeaf{nullptr};
   TLeaf *m_eventLeaf{nullptr};

   // trigger bits of the "trigger" collections, read for all events up front
   std::vector<std::string>      m_triggerNames;  // branch names, e.g. HLT_IsoMu24
   std::vector<std::vector<int>> m_firedTriggers; // per event, indices in m_triggerNames

   static double leafValue(TLeaf *l, Long64_t entry)
   {
      if (!l)
         return 0;
      l->GetBranch()->GetEntry(entry);
      return l->GetValue();
   }

   void LoadTriggers(const std::string &file)
   {
      std::vector<std::string> prefixes;
      for (const auto &c : m_config["collections"])
         if (c.value("trigger", false))
            prefixes.push_back(c["name"].get<std::string>() + "_");
      if (prefixes.empty())
         return;

      std::unique_ptr<TFile> f(TFile::Open(file.c_str()));
      TTree *tree = f ? f->Get<TTree>("Events") : nullptr;
      if (!tree)
         return;

      auto t0 = std::chrono::steady_clock::now();
      Long64_t n = tree->GetEntries();
      m_firedTriggers.assign(n, {});
      // branch by branch, so that each basket is read and unzipped once
      for (auto *obj : *tree->GetListOfBranches())
      {
         auto *br = static_cast<TBranch *>(obj);
         std::string name = br->GetName();
         bool match = false;
         for (auto &p : prefixes)
            match = match || name.compare(0, p.size(), p) == 0;
         TLeaf *leaf = match ? static_cast<TLeaf *>(br->GetListOfLeaves()->At(0)) : nullptr;
         if (!leaf || br->GetListOfLeaves()->GetEntries() != 1 || leaf->GetLenStatic() != 1 || leaf->GetLeafCount())
            continue; // not a scalar trigger bit

         int id = m_triggerNames.size();
         m_triggerNames.push_back(name);
         for (Long64_t e = 0; e < n; ++e)
         {
            br->GetEntry(e);
            if (leaf->GetValue() != 0)
               m_firedTriggers[e].push_back(id);
         }
         br->DropBaskets("all");
      }
      std::string patterns;
      for (auto &p : prefixes)
         patterns += (patterns.empty() ? "" : " ") + p + "*";
      printf("NanoProvider: %zu trigger bits (%s) read for %lld events in %.1f s\n", m_triggerNames.size(),
             patterns.c_str(), n, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
   }

public:
   NanoProvider(const std::string &file, const nlohmann::json &config) : m_config(config), m_title(file)
   {
      // trigger entries are not collections; LoadTriggers() reads them
      for (const auto &c : m_config["collections"])
         if (!c.value("trigger", false))
            m_event.RegisterMamaCollection(c["name"]);

      m_event.LoadFile(file);
      m_event.GotoEvent(0);

      if (auto tree = dynamic_cast<TTree *>(m_event.GetFile()->Get("Events")))
      {
         m_runLeaf = tree->GetLeaf("run");
         m_lumiLeaf = tree->GetLeaf("luminosityBlock");
         m_eventLeaf = tree->GetLeaf("event");
      }

      LoadTriggers(file);
   }

   const std::string &GetTitle() const override { return m_title; }

   Long64_t GetNumEvents() override { return m_event.GetNumEvents(); }
   Long64_t GetEventIdx() const override { return m_event.GetEvent(); }
   void     GotoEvent(int eventIdx) override { m_event.GotoEvent(eventIdx); }

   FWEventId GetEventId() override
   {
      Long64_t entry = m_event.GetEvent();
      return FWEventId{UInt_t(leafValue(m_runLeaf, entry)),
                       UInt_t(leafValue(m_lumiLeaf, entry)),
                       Long64_t(leafValue(m_eventLeaf, entry))};
   }

   std::vector<FWCollectionSpec> GetCollectionSpecs() override
   {
      std::vector<FWCollectionSpec> specs;
      for (const auto &c : m_config["collections"])
      {
         std::string name = c["name"];
         if (name == "EventInfo" || c.value("trigger", false))
            continue;
         if ( ! m_event.RefColl(name).is_usable())
            continue; // LoadFile() printed why

         FWCollectionSpec s;
         s.m_name = name;
         s.m_itemClass = m_event.RefColl(name).get_item_class()->GetName();
         s.m_proxyBuilder = c.value("proxyBuilder", "");
         // A templated builder treats every item as the class in its template
         // argument, so that must be the collection's own class: a mismatch,
         // e.g. VertexProxyBuilder<nanoaod::PV> for BeamSpot, reads past the
         // end of the item's members.
         auto lt = s.m_proxyBuilder.find('<'), gt = s.m_proxyBuilder.rfind('>');
         if (lt != std::string::npos && gt != std::string::npos && gt > lt)
         {
            std::string arg = s.m_proxyBuilder.substr(lt + 1, gt - lt - 1);
            arg.erase(0, arg.find_first_not_of(' '));
            arg.erase(arg.find_last_not_of(' ') + 1);
            if (arg != s.m_itemClass)
            {
               printf("Collection %s: proxy builder %s is for %s, not %s; showing it in the table only. "
                      "Use %s<%s> in the config.\n",
                      name.c_str(), s.m_proxyBuilder.c_str(), arg.c_str(), s.m_itemClass.c_str(),
                      s.m_proxyBuilder.substr(0, lt).c_str(), s.m_itemClass.c_str());
               s.m_proxyBuilder.clear();
            }
         }
         s.m_color = c.value("color", int(kBlue));
         s.m_filter = c.value("filter", "");
         if (c.contains("var"))
            s.m_varConfig = c["var"].dump();
         specs.push_back(s);
      }
      return specs;
   }

   void GetItems(const std::string &collection, std::vector<void *> &items) override
   {
      nanoaod::MamaCollection &mc = m_event.RefColl(collection);
      for (int i = 0; i < mc.get_n_entries(); ++i)
         items.push_back(mc.get_item(i));
   }

   // the jets in the table view at startup, if there are any; else the first collection
   std::string GetTableCollection() override { return "Jet"; }

   bool HasTriggers() override { return !m_triggerNames.empty(); }

   void GetFiredTriggers(Long64_t eventIdx, std::vector<std::string> &names) override
   {
      names.clear();
      if (eventIdx < 0 || eventIdx >= (Long64_t)m_firedTriggers.size())
         return;
      for (int id : m_firedTriggers[eventIdx])
         names.push_back(m_triggerNames[id]);
   }

   void SetupTables(ROOT::Experimental::REveTableViewInfo *tableInfo) override
   {
      tableInfo->table("nanoaod::Jet").column("pt", 1, "i.pt()").column("eta", 3, "i.eta()").column("phi", 3, "i.phi()");
      tableInfo->table("nanoaod::Electron").column("pt", 1, "i.pt()").column("eta", 3, "i.eta()").column("phi", 3, "i.phi()");
      tableInfo->table("nanoaod::MET").column("pt", 1, "i.pt()");
      tableInfo->table("nanoaod::PV").column("x", 3, "i.x()").column("y", 3, "i.y()").column("z", 3, "i.z()");
   }
};

#endif
