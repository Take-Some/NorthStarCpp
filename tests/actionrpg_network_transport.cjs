"use strict";
const assert=require("node:assert/strict");
const net=require("node:net");
const {createServer,PROTOCOL}=require("../tools/actionrpg_authority_server.cjs");
async function main(){
    assert.throws(()=>createServer({host:"0.0.0.0",port:0,token:"short"}));
    console.log("PASS no unprotected network/LAN bind");
    const app=createServer({host:"127.0.0.1",port:0,token:"integration-secret-123"});
    const address=await app.listen();
    const clients=[];
    async function connect(){
        const socket=net.createConnection({host:"127.0.0.1",port:address.port});
        await new Promise((ok,no)=>{socket.once("connect",ok);socket.once("error",no);});
        socket.setEncoding("utf8");
        let buffer="",waiter=null,queue=[];
        socket.on("data",(chunk)=>{
            buffer+=chunk;
            while(buffer.includes("\n")){
                const at=buffer.indexOf("\n");
                const line=JSON.parse(buffer.slice(0,at));
                buffer=buffer.slice(at+1);
                if(waiter){const next=waiter;waiter=null;next(line);}
                else queue.push(line);
            }
        });
        const handle={
            socket,
            send:(message)=>socket.write(JSON.stringify(message)+"\n"),
            recv:()=>new Promise((ok,no)=>{
                if(queue.length)return ok(queue.shift());
                waiter=ok;
                socket.once("error",no);
            })
        };
        clients.push(handle);
        return handle;
    }
    try{
        const alice=await connect();
        alice.send({kind:"join",protocol:PROTOCOL,token:"integration-secret-123"});
        const joinA=await alice.recv();
        assert.equal(joinA.ok,true);
        assert.equal(joinA.snapshot.actors[0].attributes.health,1000);
        console.log("PASS first TCP client authenticated and state snapshot");
        const bob=await connect();
        bob.send({kind:"join",protocol:PROTOCOL,token:"integration-secret-123"});
        const joinB=await bob.recv();
        assert.equal(joinB.ok,true);
        assert.equal(app.authority.clientCount,2);
        console.log("PASS second TCP session joins same authoritative world");
        // The old client-supplied target/damage instant attack is no longer
        // permitted by the real dedicated authority.
        const attack={seq:1,type:"attack",weapon:"sword",
                      attack:"light",targetId:joinB.actorId};
        alice.send({kind:"request",payload:attack});
        const denied=await alice.recv();
        assert.equal(denied.reason,"legacy_attack_requires_server_montage_hit");
        console.log("PASS unsafe legacy client-selected target damage rejected");
        alice.send({kind:"request",payload:attack});
        const duplicate=await alice.recv();
        assert.equal(duplicate.reason,"replayed_or_out_of_order");
        console.log("PASS replayed network sequence rejected");
        const activation={seq:2,type:"ability_begin",action:"sword_light"};
        alice.send({kind:"request",payload:activation});
        const began=await alice.recv();
        assert.deepEqual([began.ok,began.type,began.montage],
                         [true,"ability_started","AM_Attack_Sword"]);
        console.log("PASS original sword montage authority activation over TCP");
        bob.send({kind:"request",payload:{seq:2,type:"snapshot"}});
        const current=await bob.recv();
        assert.equal(current.ok,true);
        assert.equal(current.snapshot.actors.find(x=>x.id===joinB.actorId).attributes.health,1000);
        assert.equal(current.snapshot.actors.find(x=>x.id===joinA.actorId).transform.montage.name,
          "AM_Attack_Sword");
        console.log("PASS peer snapshot contains source montage without fake damage");
        const bad=await connect();
        bad.send({kind:"join",protocol:PROTOCOL,token:"bad-token"});
        const rejected=await bad.recv();
        assert.equal(rejected.reason,"join_denied");
        console.log("PASS incorrect authentication token rejected");
    }finally{
        for(const c of clients)c.socket.destroy();
        await app.close();
    }
    console.log("ActionRPG native TCP authority: 7 integration checks passed.");
}
main().catch(e=>{console.error(e);process.exitCode=1;});
