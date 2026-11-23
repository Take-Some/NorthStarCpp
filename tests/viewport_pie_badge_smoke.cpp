#include "../engine/northstarcpp/modules/viewport/viewport_pie_badge.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
using namespace northstarcpp;
static void require(bool okay,char const* msg) {
    if(!okay)throw std::runtime_error(msg);
}
static UiDocumentNode const& last(UiDocument const& doc,int offset) {
    return doc.nodes.at(doc.nodes.size()-3+offset);
}
static UiPropertyValue const& prop(UiDocumentNode const& node,
                                   std::string const& name) {
    auto it=std::find_if(node.properties.begin(),node.properties.end(),
        [&](auto const& pair){return pair.first==name;});
    if(it==node.properties.end())throw std::runtime_error("Missing badge "+name);
    return it->second;
}
static void verify(UiDocument const& composed,std::size_t original) {
    require(composed.nodes.size()==original+3,"badge not appended LAST");
    auto const& panel=last(composed,0);
    auto const& accent=last(composed,1);
    auto const& text=last(composed,2);
    require(panel.kind==NORTHSTAR_UI_PANEL,"badge panel kind");
    require(panel.parent.empty(),"badge must be screen-root child");
    require(accent.parent==panel.id && text.parent==panel.id,
        "badge child hierarchy");
    require(prop(panel,"position").text=="absolute","absolute badge placement");
    require(prop(panel,"x").number==16 && prop(panel,"y").number==16,
        "badge position must stay fixed across game HUD and resolutions");
    require(prop(panel,"x_percent").number==0 &&
            prop(panel,"y_percent").number==0,
            "game UI flow must not displace the badge");
    require(prop(text,"text").text=="PLAYING FROM EDITOR","badge exact label");
    require(prop(text,"color").rgba==0xf4f7ffff,"badge text contrast");
    require(prop(accent,"background").rgba==0xf3c54bff,"brand accent");
}
int main() {
    UiDocument empty;
    UiDocument detached=empty;
    viewport_detail::append_pie_badge(detached);
    verify(detached,0);
    require(empty.nodes.empty(),"must not mutate game documents");
    // Simulate multiple projects replacing their entire HUD on a running
    // session. The overlay is rebuilt from host state every draw, not from
    // a transient QWidget visibility or one-time scene initialization.
    for(int frame=0;frame<600;++frame) {
        UiDocument doc;
        if(frame%3!=0) {
            UiDocumentNode game;
            game.id=frame%2?"projectA.hud":"projectB.hud";
            game.kind=NORTHSTAR_UI_PANEL;
            doc.nodes.push_back(game);
        }
        auto source=doc;
        viewport_detail::append_pie_badge(doc);
        verify(doc,source.nodes.size());
        require(source.nodes.size()+3==doc.nodes.size(),"unexpected mutation");
        if(!source.nodes.empty())
            require(doc.nodes.front()==source.nodes.front(),
                    "game HUD altered by host badge");
    }
    std::cout<<"PASS PIE screen GPU document badge 600 project HUD transitions\n";
}
