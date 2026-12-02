#pragma once
#include <algorithm>
#include <utility>
#include <vector>

// Session-only Inspect history. Preserve both matching precedence and exported
// change lines when an edit replaces an existing rule.
template<class Rule,class Change>
class PsoOverrideHistory {
  struct Step { Rule edited;std::vector<Rule> rules;std::vector<Change> changes; };
  std::vector<Step> steps;
public:
  bool empty() const {return steps.empty();}
  void clear(){steps.clear();}
  void remember(const Rule& edited,const std::vector<Rule>& rules,const std::vector<Change>& changes){
    if(steps.size()==128)steps.erase(steps.begin());
    steps.push_back({edited,rules,changes});
  }
  bool undo(std::vector<Rule>& rules,std::vector<Change>& changes){
    if(steps.empty())return false;
    auto step=std::move(steps.back());steps.pop_back();
    rules=std::move(step.rules);changes=std::move(step.changes);return true;
  }
  // Revert Selected is final for that rule: later Undo of an unrelated edit
  // must not resurrect the selected rule from an older snapshot.
  template<class Matches>
  void discard_matching(Matches matches){
    steps.erase(std::remove_if(steps.begin(),steps.end(),[&](const Step& s){return matches(s.edited);}),steps.end());
    for(auto& step:steps){
      step.rules.erase(std::remove_if(step.rules.begin(),step.rules.end(),matches),step.rules.end());
      step.changes.erase(std::remove_if(step.changes.begin(),step.changes.end(),[&](const Change& c){return matches(c.o);}),step.changes.end());
    }
  }
};
