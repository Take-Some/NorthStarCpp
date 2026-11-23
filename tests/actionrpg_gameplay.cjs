"use strict";
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const base = path.resolve(__dirname, "..", "..", "Projects", "ActionRPG_NorthStar");
const source = fs.readFileSync(path.join(base, "assets", "scripts", "rpg_core.js"), "utf8");
const RPG = new Function(source + "\nreturn ActionRPG;")();
let count = 0;
function test(name, run) {
    run(); count++; console.log("PASS " + name);
}
test("UE RPGAttributeSet defaults", () => {
    assert.deepEqual({...new RPG.Attributes().snapshot()}, {
        health:1, maxHealth:1, mana:0, maxMana:0,
        attackPower:1, defensePower:1, moveSpeed:1
    });
});
test("max health rescales health proportionally", () => {
    const a = new RPG.Attributes({health:50,maxHealth:100});
    a.set("maxHealth",200);
    assert.equal(a.get("health"),100);
});
test("max mana with zero prior maximum matches UE", () => {
    const a = new RPG.Attributes();
    a.set("maxMana",30);
    assert.equal(a.get("mana"),30);
});
test("health and mana clamps", () => {
    const a = new RPG.Attributes({health:80,maxHealth:100,mana:8,maxMana:10});
    a.modify("health",-200); a.modify("mana",50);
    assert.equal(a.get("health"),0); assert.equal(a.get("mana"),10);
});
test("attack power captured in damage spec", () => {
    const attacker = new RPG.Attributes({attackPower:3});
    const target = new RPG.Attributes({health:100,maxHealth:100,defensePower:2});
    const spec = attacker.makeDamageSpec(10,["Damage.Melee"]);
    attacker.set("attackPower",200);
    assert.equal(target.receiveDamage(spec),15);
    assert.equal(target.get("health"),85);
});
test("zero defense treated as one", () => {
    const a = new RPG.Attributes({health:20,maxHealth:20,defensePower:0});
    assert.equal(a.receiveDamage({baseDamage:6,attackSnapshot:2}),12);
});
test("non-positive computed damage does not heal", () => {
    const a = new RPG.Attributes({health:9,maxHealth:20,defensePower:-1});
    assert.equal(a.receiveDamage({baseDamage:6,attackSnapshot:2}),0);
    assert.equal(a.get("health"),9);
});
test("damage cannot subtract more health than present", () => {
    const a = new RPG.Attributes({health:3,maxHealth:30});
    assert.equal(a.receiveDamage({baseDamage:400,attackSnapshot:1}),3);
    assert.equal(a.get("health"),0);
});
test("ability cost and cooldown", () => {
    const source = new RPG.Attributes({maxMana:20,mana:20,attackPower:2});
    const target = new RPG.Attributes({maxHealth:100,health:100,defensePower:2});
    const system = new RPG.Abilities(source);
    system.grant({id:"melee",tags:["Attack.Melee"],manaCost:5,cooldown:2,damage:7});
    assert.equal(system.activate("melee",target).damage,7);
    assert.equal(source.get("mana"),15);
    assert.equal(system.activate("melee",target).reason,"cooldown");
    system.tick(2.1);
    assert.equal(system.activate("melee",target).ok,true);
    assert.equal(target.get("health"),86);
});
test("insufficient mana does not use cooldown", () => {
    const stats = new RPG.Attributes({maxMana:5,mana:1});
    const abilities = new RPG.Abilities(stats);
    abilities.grant({id:"high_cost",manaCost:4,cooldown:5});
    assert.equal(abilities.activate("high_cost").reason,"insufficient_mana");
    assert.equal(abilities.remaining("high_cost"),0);
});
test("inventory count, slot uniqueness, remove", () => {
    const i = new RPG.Inventory();
    i.add("weapon.sword",2,3); i.add("weapon.sword",1,3);
    assert.equal(i.count("weapon.sword"),3);
    i.equip("weapon.0","weapon.sword");
    i.equip("weapon.1","weapon.sword");
    assert.equal(i.equipped("weapon.0"),null);
    assert.equal(i.equipped("weapon.1"),"weapon.sword");
    i.remove("weapon.sword",2);
    assert.equal(i.count("weapon.sword"),1);
    i.remove("weapon.sword",0);
    assert.equal(i.equipped("weapon.1"),null);
});
test("save restoration preserves stats inventory cooldowns", () => {
    const stats = new RPG.Attributes({health:80,maxHealth:100,mana:20,maxMana:20});
    const inv = new RPG.Inventory();
    const abilities = new RPG.Abilities(stats);
    abilities.grant({id:"dodge",cooldown:3}); abilities.activate("dodge");
    inv.add("potion.01",3,2); inv.equip("consumable.0","potion.01");
    const serialized = JSON.parse(JSON.stringify(RPG.save(stats,inv,abilities,"test")));
    const nStats = new RPG.Attributes(), nInv = new RPG.Inventory();
    const nAbilities = new RPG.Abilities(nStats);
    nAbilities.grant({id:"dodge",cooldown:3});
    RPG.restore(serialized,nStats,nInv,nAbilities);
    assert.equal(nStats.get("health"),80);
    assert.equal(nInv.count("potion.01"),3);
    assert.equal(nInv.equipped("consumable.0"),"potion.01");
    assert.equal(nAbilities.remaining("dodge"),3);
});
test("corrupt inventory does not mutate live state", () => {
    const stats = new RPG.Attributes(), inv = new RPG.Inventory();
    inv.add("good.item",2);
    const abilities = new RPG.Abilities(stats);
    const save = RPG.save(stats,inv,abilities);
    const bad = {...save,inventory:{inventoryData:[{item:"bad.item",count:0,level:1}],
                                    slottedItems:[]}};
    assert.throws(() => RPG.restore(bad,stats,inv,abilities));
    assert.equal(inv.count("good.item"),2);
});
test("invalid ids, negative ticks rejected", () => {
    const i = new RPG.Inventory();
    assert.throws(() => i.add("../parent",1));
    const abilities = new RPG.Abilities(new RPG.Attributes());
    assert.throws(() => abilities.grant({id:"invalid name"}));
    assert.throws(() => abilities.tick(-1));
});
console.log("ActionRPG gameplay core: " + count + " tests passed.");
