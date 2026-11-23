#!/usr/bin/env node
/* NorthStar ActionRPG native dedicated-server prototype.
 *
 * A real TCP/JSONL authority transport for the original-source gameplay
 * tables; NOT Unreal NetDriver/Gameplay Ability replication compatibility.
 *
 * --host 127.0.0.1 --port 27665 for local integration tests.
 * Binding outside loopback requires NORTHSTAR_ARPG_LAN_TOKEN >=32 characters.
 * No TLS: private trusted LAN only; never expose directly to the Internet.
 *
 * Does not manipulate NorthStar scene entities yet; server-side combat
 * health/snapshots are independent until a native engine.net client exists.
 */
"use strict";
const net=require("node:net");
const crypto=require("node:crypto");
const fs=require("node:fs");
const path=require("node:path");
const BASE=path.resolve(__dirname,"..","..","Projects","ActionRPG_NorthStar","assets");
const read=(p)=>fs.readFileSync(path.join(BASE,"scripts",p),"utf8");
const CATALOG=JSON.parse(fs.readFileSync(path.join(BASE,"data","actionrpg_original_gameplay.json"),"utf8"));
const EXACT_WAVES=JSON.parse(fs.readFileSync(path.join(BASE,"data","actionrpg_original_waves.json"),"utf8"));
const SOURCE_MONTAGES=JSON.parse(fs.readFileSync(path.join(BASE,"data","actionrpg_original_montages.json"),"utf8"));
const SOURCE_BEHAVIOR=JSON.parse(fs.readFileSync(path.join(BASE,"data","actionrpg_original_behavior_trees.json"),"utf8"));
if(SOURCE_BEHAVIOR.source_native_unreal_nodes!==78)
    throw new Error("Original Unreal BT_NPC/BT_Boss/BB_Base source missing");
if(SOURCE_MONTAGES.all_original_notifies!==140 || SOURCE_MONTAGES.all_source_montages!==20)
    throw new Error("Source original AnimMontage/AnimNotify catalog is missing");
const SOURCE_SCENE=JSON.parse(fs.readFileSync(path.join(BASE,"..","migration","native_worlds",
    "ActionRPG_P_NorthStar.json"),"utf8"));
const SOURCE_MARKERS=SOURCE_SCENE.source_wave_spawn_markers;
const COLLISION_REPORT=JSON.parse(fs.readFileSync(path.join(BASE,"..","migration",
    "native_collision_cook_report.json"),"utf8"));
const WORLD_COLLISION=require("./actionrpg_server_geometry.cjs").loadWorld(
    BASE,SOURCE_SCENE,COLLISION_REPORT);
if(WORLD_COLLISION.sourceSolidInstances!==112 ||
   WORLD_COLLISION.originalSourceShapes!==14)
    throw new Error("Original static triangle world collision isn't fully cooked");
const SOURCE_SPAWN=SOURCE_SCENE.qa_player.qa_pawn_spawn;
if (!EXACT_WAVES.verified_exact_source_classes ||
    EXACT_WAVES.waves.length!==5 || SOURCE_MARKERS?.length!==5 ||
    SOURCE_SPAWN?.length!==3)
    throw new Error("Native ActionRPG original wave source markers are not accepted");
const RPG=new Function(
    read("rpg_core.js")+"\nconst ActionRPGOriginalData="+JSON.stringify(CATALOG)+";\n"+
    read("rpg_progression.js")+"\n"+read("rpg_waves.js")+"\n"+
    read("rpg_montage_timeline.js")+"\n"+read("rpg_ai_blackboard.js")+"\n"+
    read("rpg_server_abilities.js")+"\n"+
    read("rpg_replication.js")+
    "\nreturn ActionRPGReplication;"
)();

const MAX_LINE=12*1024;
const MAX_MESSAGES_PER_SECOND=80;
const PROTOCOL=RPG.version;
function validPort(x){
    const n=Number(x);
    if(!Number.isSafeInteger(n)||n<0||n>65535)
        throw new RangeError("Invalid TCP port");
    return n;
}
function isLoopback(host){
    return host==="127.0.0.1"||host==="::1"||host==="localhost";
}
function validToken(expected,provided){
    if(!expected)return true;
    if(typeof provided!=="string")return false;
    const a=Buffer.from(expected,"utf8"), b=Buffer.from(provided,"utf8");
    return a.length===b.length && crypto.timingSafeEqual(a,b);
}
function createServer({host="127.0.0.1",port=27665,
                       token=process.env.NORTHSTAR_ARPG_LAN_TOKEN||""}={}){
    port=validPort(port);
    if(typeof host!=="string"||!host||host.length>255)
        throw new TypeError("Invalid bind host");
    if(!isLoopback(host) && Buffer.byteLength(token)<32)
        throw new Error("LAN binding requires a secret >=32 bytes");
    const authority=new RPG.Authority({
        spawn:{x:SOURCE_SPAWN[0],y:SOURCE_SPAWN[1],z:SOURCE_SPAWN[2]},
        waves:EXACT_WAVES,markers:SOURCE_MARKERS,
        combat:SOURCE_MONTAGES,strictCombat:true,geometry:WORLD_COLLISION,
        behavior:SOURCE_BEHAVIOR,npcAI:true});
    const connections=new Set();
    const server=net.createServer((socket)=>{
        connections.add(socket);
        let session=null;
        let data="";
        let windowStart=Date.now();
        let commandCount=0;
        socket.setEncoding("utf8");
        socket.setTimeout(30000);
        socket.on("timeout",()=>socket.destroy());
        function reply(message) {
            if(socket.destroyed)return;
            const line=JSON.stringify(message)+"\n";
            if(Buffer.byteLength(line,"utf8")>MAX_LINE)
                return socket.destroy();
            socket.write(line);
        }
        function processLine(line){
            const now=Date.now();
            if(now-windowStart>=1000){
                windowStart=now;commandCount=0;
            }
            if(++commandCount>MAX_MESSAGES_PER_SECOND){
                reply({ok:false,reason:"rate_limit"});
                socket.destroy();return;
            }
            let m;
            try{
                m=JSON.parse(line);
                if(!m||typeof m!=="object"||Array.isArray(m))
                    throw new Error("invalid");
            }catch{
                reply({ok:false,reason:"malformed_json"});return;
            }
            if(session===null){
                if(m.kind!=="join"||m.protocol!==PROTOCOL||
                   !validToken(token,m.token)){
                    reply({ok:false,reason:"join_denied"});
                    return socket.destroy();
                }
                const clientId="client-"+crypto.randomBytes(12).toString("hex");
                const actorId="actor-"+crypto.randomBytes(12).toString("hex");
                try{
                    const snapshot=authority.attach(clientId,actorId,
                                                    {level:1,archetype:"player"});
                    session={clientId,actorId};
                    reply({ok:true,kind:"joined",protocol:PROTOCOL,
                           clientId,actorId,snapshot});
                }catch(err){
                    reply({ok:false,reason:"session_full"});
                    socket.destroy();
                }
                return;
            }
            if(m.kind!=="request"||!m.payload){
                reply({ok:false,reason:"bad_message"});
                return;
            }
            const response=authority.request(session.clientId,m.payload);
            reply({kind:"response",...response});
        }
        socket.on("data",(chunk)=>{
            data+=chunk;
            if(Buffer.byteLength(data,"utf8")>MAX_LINE*2){
                socket.destroy();return;
            }
            while(data.includes("\n")){
                const at=data.indexOf("\n");
                const line=data.slice(0,at);
                data=data.slice(at+1);
                if(Buffer.byteLength(line,"utf8")>MAX_LINE){
                    socket.destroy();return;
                }
                processLine(line);
                if(socket.destroyed)break;
            }
        });
        socket.on("error",()=>{});
        socket.on("close",()=>{
            connections.delete(socket);
            if(session!==null)authority.detach(session.clientId);
        });
    });
    const clock=setInterval(()=>{authority.tick(1/30);},1000/30);
    clock.unref();
    server.on("close",()=>clearInterval(clock));
    return {
        server,
        authority,
        listen:()=>new Promise((resolve,reject)=>{
            server.once("error",reject);
            server.listen(port,host,()=>{
                server.off("error",reject);
                resolve(server.address());
            });
        }),
        close:()=>new Promise((resolve,reject)=>{
            clearInterval(clock);
            for(const client of connections)client.destroy();
            server.close((e)=>e?reject(e):resolve());
        })
    };
}
function argv(){
    const args=process.argv.slice(2);
    const options={};
    for(let i=0;i<args.length;i++){
        if((args[i]==="--port"||args[i]==="--host")&&i+1<args.length)
            options[args[i].slice(2)]=args[++i];
        else throw new Error("Usage: node actionrpg_authority_server.cjs --host HOST --port PORT");
    }
    return options;
}
if(require.main===module){
    (async()=>{
        const options=argv();
        const app=createServer(options);
        const address=await app.listen();
        console.log("[NorthStar ActionRPG] TCP authority listening on "+
            address.address+":"+address.port+" protocol="+PROTOCOL);
        console.log("[NorthStar ActionRPG] Unreal NetDriver compatibility: NO.");
        const quit=()=>{app.close().then(()=>process.exit(0)).catch(()=>process.exit(1));};
        process.once("SIGTERM",quit);
        process.once("SIGINT",quit);
    })().catch(e=>{console.error(e.message);process.exitCode=1;});
}
module.exports={createServer,PROTOCOL};
