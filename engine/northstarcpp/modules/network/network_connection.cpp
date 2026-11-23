// Optional native script provider for engine.network.connection.
// NorthStar TCP JSONL, not Unreal NetDriver. Private LAN only.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <northstarcpp/module.h>
#include <northstarcpp/script_service_plugin.h>
#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>
#include <cstring>
#include <cstdint>
#include <cctype>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
namespace {
namespace pt=boost::property_tree;
constexpr char ns[]="engine.network.connection";
thread_local std::string error;
std::string escape(std::string const& v){
 std::ostringstream s;s<<'"';
 for(char c:v){if(c=='"'||c=='\\')s<<'\\';if(c=='\n')s<<"\\n";else s<<c;}
 s<<'"';return s.str();
}
pt::ptree arg(char const* v,unsigned n){
 if(!v || n>12288)throw std::runtime_error("Invalid arguments");
 std::istringstream in(std::string(v,n));pt::ptree p;pt::read_json(in,p);
 if(p.size()!=1)throw std::runtime_error("Expected one network argument");
 return p.begin()->second;
}
struct Client {
 SOCKET sock=INVALID_SOCKET;
 bool pending=false,connected=false,joined=false,sent_hello=false;
 std::string token,buffer,out,result,actor;
 Client(){WSADATA d{};if(WSAStartup(MAKEWORD(2,2),&d))throw std::runtime_error("WSAStartup failed");}
 ~Client(){close();WSACleanup();}
 void close(){
  if(sock!=INVALID_SOCKET)closesocket(sock);
  sock=INVALID_SOCKET;pending=connected=joined=sent_hello=false;
  token.clear();buffer.clear();out.clear();actor.clear();
 }
 void queue(std::string s){
  if(out.size()+s.size()>65536)throw std::runtime_error("Send queue full");
  out+=std::move(s);
 }
 void update(){
  if(pending){
   fd_set w{},e{};FD_ZERO(&w);FD_ZERO(&e);FD_SET(sock,&w);FD_SET(sock,&e);
   timeval tv{0,0};int v=select(0,nullptr,&w,&e,&tv);
   if(v<0)throw std::runtime_error("TCP select error");
   if(v>0){
    int code=0,len=sizeof(code);
    getsockopt(sock,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&code),&len);
    if(code){close();throw std::runtime_error("TCP connect failed: "+std::to_string(code));}
    connected=true;pending=false;
   }
  }
  if(connected&&!sent_hello){
   queue(std::string("{\"kind\":\"join\",\"protocol\":\"northstar.actionrpg.net.v1\",\"token\":")
          +escape(token)+"}\n");sent_hello=true;
  }
  while(connected&&!out.empty()){
   int n=send(sock,out.data(),static_cast<int>(out.size()),0);
   if(n>0)out.erase(0,n);
   else if(n<0&&WSAGetLastError()==WSAEWOULDBLOCK)break;
   else{close();throw std::runtime_error("TCP send failed");}
  }
 }
 std::vector<std::string> receive(){
  update();
  char b[4096];std::vector<std::string> events;
  while(connected){
   int n=recv(sock,b,sizeof(b),0);
   if(n>0){buffer.append(b,n);if(buffer.size()>65536)
       {close();throw std::runtime_error("TCP input too long");}
       if(n<sizeof(b))break;
   }else if(n==0){close();break;}
   else if(WSAGetLastError()==WSAEWOULDBLOCK)break;
   else{close();throw std::runtime_error("TCP receive failed");}
  }
  while(events.size()<64){
   auto end=buffer.find('\n');if(end==std::string::npos)break;
   std::string line=buffer.substr(0,end);buffer.erase(0,end+1);
   if(line.size()>12288){close();throw std::runtime_error("Message too long");}
   std::istringstream stream(line);pt::ptree message;pt::read_json(stream,message);
   if(message.get<std::string>("kind","")=="joined"&&message.get<bool>("ok",false)){
    actor=message.get<std::string>("actorId","");
    if(actor.empty()||actor.size()>80)throw std::runtime_error("Invalid joined reply");
    joined=true;
   }
   events.push_back(std::move(line));
  }
  return events;
 }
 std::string state()const{
  return std::string("{\"connected\":")+(connected?"true":"false")+
   ",\"connecting\":"+(pending?"true":"false")+",\"joined\":"+
   (joined?"true":"false")+",\"actorId\":"+escape(actor)+"}";
 }
};
void* create(NorthStarScriptHostCall,void*){
 try{return new Client();}catch(std::exception const& e){error=e.what();return nullptr;}
}
void destroy(void* p){delete static_cast<Client*>(p);}
int supports(void*,char const* m){
 return m && (!std::strcmp(m,"connect")||!std::strcmp(m,"poll")||
               !std::strcmp(m,"send")||!std::strcmp(m,"disconnect")||
               !std::strcmp(m,"state"));
}
int invoke(void* p,char const* m,char const* json,std::uint32_t len,
           NorthStarScriptResult* res){
 try {
  if(!p||!m||!res||res->size<sizeof(*res))throw std::runtime_error("Invalid network ABI");
  auto& client=*static_cast<Client*>(p);
  if(!std::strcmp(m,"connect")){
   auto q=arg(json,len);
   std::string host=q.get<std::string>("host","127.0.0.1");
   int port=q.get<int>("port",27665);
   std::string token=q.get<std::string>("token","");
   in_addr ipv4{};
   if(inet_pton(AF_INET,host.c_str(),&ipv4)!=1||port<1||port>65535)
    throw std::runtime_error("Host must be IPv4 and TCP port valid");
   auto ip=ntohl(ipv4.S_un.S_addr);
   bool private_ip=(ip>>24)==127 || (ip>>24)==10 || (ip>>16)==0xC0A8 ||
                  (ip>>20)==0xAC1;
   if(!private_ip||token.size()>128||
      (host!="127.0.0.1" && token.size()<32))
    throw std::runtime_error("Only private LAN addresses with token >=32 allowed");
   for(char c:token)if(!std::isalnum(static_cast<unsigned char>(c))&&c!='_'&&c!='-')
    throw std::runtime_error("Token must contain base64url characters");
   client.close();client.token=token;
   client.sock=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
   if(client.sock==INVALID_SOCKET)throw std::runtime_error("TCP socket creation failed");
   u_long mode=1;if(ioctlsocket(client.sock,FIONBIO,&mode))
    throw std::runtime_error("Cannot set nonblocking mode");
   sockaddr_in addr{};addr.sin_family=AF_INET;
   addr.sin_port=htons(static_cast<unsigned short>(port));
   addr.sin_addr=ipv4;
   if(::connect(client.sock,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))==0)
    client.connected=true;
   else if(WSAGetLastError()==WSAEWOULDBLOCK)client.pending=true;
   else{int e=WSAGetLastError();client.close();
        throw std::runtime_error("TCP connect failed "+std::to_string(e));}
   client.update();client.result=client.state();
  }else if(!std::strcmp(m,"poll")){
   auto messages=client.receive();
   client.result=client.state();client.result.pop_back();
   client.result+=",\"messages\":[";
   for(std::size_t i=0;i<messages.size();i++){
    if(i)client.result+=",";
    client.result+=messages[i];
   }
   client.result+="]}";
  }else if(!std::strcmp(m,"send")){
   if(!client.joined)throw std::runtime_error("Network session is not joined");
   auto parsed=arg(json,len);
   if(!parsed.get_optional<std::string>("type"))
    throw std::runtime_error("A network action type is required");
   std::string text(json,len);
   auto a=text.find('['),b=text.find_last_of(']');
   if(a==std::string::npos||b<=a)throw std::runtime_error("Invalid JSON request");
   text=text.substr(a+1,b-a-1);
   client.queue("{\"kind\":\"request\",\"payload\":"+text+"}\n");
   client.update();client.result="{\"queued\":true}";
  }else if(!std::strcmp(m,"disconnect")){
   client.close();client.result="{\"connected\":false,\"joined\":false}";
  }else if(!std::strcmp(m,"state"))client.result=client.state();
  else throw std::runtime_error("Unsupported network method");
  res->json_utf8=client.result.c_str();
  res->json_bytes=static_cast<std::uint32_t>(client.result.size());
  return 1;
 }catch(std::exception const& e){
  error=e.what();
  if(p&&res){auto& c=*static_cast<Client*>(p);c.result=error;
    res->json_utf8=c.result.c_str();res->json_bytes=static_cast<unsigned>(c.result.size());}
  return 0;
 }catch(...){error="Unknown TCP failure";return 0;}
}
char const* last_error(){return error.c_str();}
NorthStarScriptServiceApi const net={create,destroy,supports,invoke};
NorthStarModule const module={
 sizeof(NorthStarModule),NORTHSTARCPP_MODULE_ABI,ns,"northstar.tcp","0.1.0",
 NORTHSTARCPP_SCRIPT_SERVICE_ABI,sizeof(NorthStarScriptServiceApi),&net,last_error
};
}
extern "C" NORTHSTARCPP_MODULE_EXPORT
NorthStarModule const* northstar_module_query(std::uint32_t abi,
 char const* cap,std::uint32_t version) {
 return abi==NORTHSTARCPP_MODULE_ABI&&cap&&
        !std::strcmp(cap,ns)&&version==NORTHSTARCPP_SCRIPT_SERVICE_ABI?
        &module:nullptr;
}
