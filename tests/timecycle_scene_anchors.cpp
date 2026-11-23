// Inspect NEF8 authored scene coordinates; does not modify the scene.
#include <northstarcpp/scene.hpp>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
int main(int argc,char** argv) {
 try {
  if(argc!=2)throw std::invalid_argument("usage: anchors scene.nscn");
  auto const scene=northstarcpp::load_scene(argv[1]);
  northstarcpp::Vector3 lo{1.e30f,1.e30f,1.e30f},hi{-1.e30f,-1.e30f,-1.e30f};
  size_t valid=0;
  for(auto const& o:scene.objects){
   auto const p=o.position;
   if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))continue;
   lo.x=std::min(lo.x,p.x);lo.y=std::min(lo.y,p.y);lo.z=std::min(lo.z,p.z);
   hi.x=std::max(hi.x,p.x);hi.y=std::max(hi.y,p.y);hi.z=std::max(hi.z,p.z);
   ++valid;
  }
  std::cout<<std::fixed<<std::setprecision(2)<<"scene="<<scene.name
           <<" objects="<<scene.objects.size()<<" cells="<<scene.cells.size()
           <<" finite="<<valid<<"\n";
  if(valid)std::cout<<"bounds_min="<<lo.x<<","<<lo.y<<","<<lo.z
       <<" bounds_max="<<hi.x<<","<<hi.y<<","<<hi.z<<"\n";
  for(auto const& o:scene.objects){
   auto const p=o.position;
   std::cout<<o.node.id<<"\t"<<o.name<<"\t"<<p.x<<","<<p.y<<","<<p.z
             <<"\tasset="<<o.node.asset<<"\n";
  }
  return 0;
 }catch(std::exception const& e){std::cerr<<e.what()<<"\n";return 1;}
}
