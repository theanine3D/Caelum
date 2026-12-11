#include "../caelum/gfx/modpacks.hpp"
#include <iostream>
#include <stdexcept>
using namespace caelum::mods;
static void check(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
int main(int argc,char** argv) {
  try {
    check(argc==2,"usage: pso_modpack_check fixture-directory");
    const std::string hash(64,'a');
    auto manifest=parse_manifest("CMOD1\r\n"+hash+"\tExample\thttps://example.test/mod.zip\r\n");
    check(manifest.size()==1 && manifest[0].sha256==hash,"manifest round trip");
    check(parse_manifest(std::string("CMOD1\n\0\0",8)).empty(),"wire padding");
    for(const auto& bad:std::vector<std::string>{"bad", "CMOD2\n", "CMOD1\nshort\tx\thttps://example.test/x\n", "CMOD1\n"+hash+"\tx\tfile:///x\n", "CMOD1\n"+hash+"\tx\thttps://x\n"+hash+"\ty\thttps://y\n", std::string(30001,'x')}) {
      bool rejected=false;try{parse_manifest(bad);}catch(const std::exception&){rejected=true;}check(rejected,"invalid manifest accepted");
    }
    std::filesystem::path root=argv[1];
    auto good=Pack::open(root/"good.zip");check(good->valid(),good->error.c_str());
    check(good->name=="Example & Pack" && good->author=="Test author" && good->version=="1.2","metadata");
    check(good->entries.size()==4,"nested files retained");
    check(good->read(1)==std::vector<uint8_t>({'a','b','c'}),"deflate contents");
    for(const char* name:{"missing.zip","corrupt.zip","traversal.zip","absolute.zip","duplicate.zip","badmeta.zip","badregion.zip","crc.zip","truncated.zip","encrypted.zip","symlink.zip","localname.zip","nul.zip"}) {
      auto p=Pack::open(root/name);check(!p->valid(),name);check(p->entries.empty(),"invalid pack exposes entries");
    }
    Catalog c(root/"installed");c.region="pal";c.scan();check(c.packs.empty(),"fresh catalog");
    std::string error;check(!c.install(root/"missing.zip",true,error),"invalid install accepted");
    check(c.install(root/"good.zip",false,error),error.c_str());check(!c.packs[0]->enabled,"install implicitly enabled");
    check(!c.install(root/"good.zip",true,error),"overwrite accepted");
    check(c.set_enabled(0,true,error),error.c_str());check(c.active(*c.packs[0]),"offline enabled");
    c.scan();check(c.packs[0]->enabled,"enable not persisted");
    c.online=true;check(!c.active(*c.packs[0]),"local override online");
    c.packs[0]->session=true;check(c.active(*c.packs[0]),"session override inactive");
    c.packs[0]->session=false;c.online=false;check(c.active(*c.packs[0]),"offline preference lost");
    check(c.set_enabled(0,false,error),error.c_str());c.scan();check(!c.packs[0]->enabled,"disable not persisted");
    {auto ep12=Pack::open(root/"ep12game.zip");check(!ep12->valid()&&ep12->error.find("Episode I&II")!=std::string::npos,"Episode I&II pack accepted");
     auto ep3=Pack::open(root/"ep3game.zip");check(ep3->valid(),"game=ep3 pack refused");}
    auto regional=Pack::open(root/"region.zip");check(regional->valid(),"region pack invalid");
    check(!c.compatible(*regional),"wrong region accepted");c.region="japan";check(c.compatible(*regional),"matching region rejected");
    // conflicts: a pack replacing a file an ENABLED pack replaces installs disabled and cannot be enabled before the
    // older one is disabled
    Catalog k(root/"conflicts");k.region="pal";k.scan();
    std::vector<Conflict> found;
    check(k.install(root/"first.zip",true,error,&found)&&found.empty(),"first pack install");
    auto index=[&](const char* file){for(size_t i=0;i<k.packs.size();++i)if(k.packs[i]->file.filename()==file)return i;throw std::runtime_error(file);};
    check(k.packs[index("first.zip")]->enabled,"first pack not enabled");
    check(k.install(root/"second.zip",true,error,&found),error.c_str());   // installed, not failed
    check(found.size()==1&&found[0].pack->name=="First Pack","conflict names the enabled pack");
    check(found[0].files==std::vector<std::string>({"Scenario/break01_E.bin"}),"conflict lists the enabled pack's file");
    check(!k.packs[index("second.zip")]->enabled,"conflicting pack enabled");
    check(!k.set_enabled(index("second.zip"),true,error),"conflicting pack enabled by hand");
    check(error.find("First Pack")!=std::string::npos&&error.find("Scenario/break01_E.bin")!=std::string::npos,"refusal names pack and file");
    check(k.install(root/"third.zip",true,error,&found)&&found.empty()&&k.packs[index("third.zip")]->enabled,"independent pack");
    check(k.set_enabled(index("first.zip"),false,error),error.c_str());   // the older one off: now the new one can go on
    check(k.conflicts(*k.packs[index("second.zip")]).empty(),"conflict after disabling");
    check(k.set_enabled(index("second.zip"),true,error),error.c_str());
    check(!k.set_enabled(index("first.zip"),true,error),"the other way round too");
    k.scan();check(k.packs[index("second.zip")]->enabled&&!k.packs[index("first.zip")]->enabled,"conflict state persisted");
    // card packs: caelum_cards.bin and the rule lists merge when the card numbers differ (pso_mods.cpp serves them merged)
    Catalog m(root/"cardpacks");m.region="pal";m.scan();
    auto at=[&](const char* file){for(size_t i=0;i<m.packs.size();++i)if(m.packs[i]->file.filename()==file)return i;throw std::runtime_error(file);};
    check(m.install(root/"cards_a.zip",true,error,&found)&&found.empty(),"card pack A");
    check(m.install(root/"cards_b.zip",true,error,&found)&&found.empty()&&m.packs[at("cards_b.zip")]->enabled,"card packs with other numbers conflict");
    check(m.install(root/"cards_c.zip",true,error,&found)&&found.size()==1&&!m.packs[at("cards_c.zip")]->enabled,"same card number accepted");
    check(found[0].pack->name=="Card Pack A","the clash names the pack with that card");
    check(found[0].files==std::vector<std::string>({"caelum_card_alias.txt (card 740)","caelum_cards.bin (card 740)","caelum_cardtex_4157.gvm"}),
          "the clash lists the card number");
    auto read=[&](const char* file,const char* name){const auto& p=*m.packs[at(file)];
      for(size_t i=0;i<p.entries.size();++i)if(p.entries[i].path==name)return p.read(i);throw std::runtime_error(name);};
    const auto cards=merge_files("caelum_cards.bin",{read("cards_a.zip","caelum_cards.bin"),read("cards_b.zip","caelum_cards.bin")});
    check(merge_cards("caelum_cards.bin",cards)==std::vector<unsigned>({740,742}),"merged cards");
    check(cards.size()==20+2*(8+0x128)+2*(4+0x400)&&cards[8]==2&&cards[16]==2,"merged header counts");
    const auto rules=merge_files("caelum_card_alias.txt",{read("cards_a.zip","caelum_card_alias.txt"),read("cards_b.zip","caelum_card_alias.txt")});
    check(merge_cards("caelum_card_alias.txt",rules)==std::vector<unsigned>({740,742}),"merged rule lines");
    check(mergeable_file("caelum_story_chars.txt")&&!mergeable_file("caelum_com_decks.txt"),"mergeable list");
    bool damaged=false;try{merge_cards("caelum_cards.bin",{'C','C','M','G'});}catch(const std::exception&){damaged=true;}check(damaged,"damaged card file accepted");
    std::cout<<"Modpack verification, installation, persistence, region, online policy, conflict and card merge checks passed\n";
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
