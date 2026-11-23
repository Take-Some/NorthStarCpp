    // Real collision/LOS-aware radial damage, not a VFX-only explosion.
    // The caller must provide a genuine native projectile/contact trigger.
    class WeaponExplosions {
        static detonate({position,radius,damage,minimumDamage=0,
                         sourceId=null,shotId=null,bypassArmor=0,
                         impulse=0,occlusion=true,emitVfx=true}={}) {
            const point=p=>p && [p.x,p.y,p.z].every(Number.isFinite);
            if(!point(position) || !Number.isFinite(radius) ||
               radius<=0 || radius>100 ||
               !Number.isFinite(damage) || damage<0 || damage>1000000 ||
               !Number.isFinite(minimumDamage) ||
               minimumDamage<0 || minimumDamage>damage ||
               !Number.isFinite(bypassArmor) ||
               bypassArmor<0 || bypassArmor>1 ||
               !Number.isFinite(impulse) || impulse<0 || impulse>100000 ||
               typeof occlusion!=="boolean" || typeof emitVfx!=="boolean" ||
               (sourceId!==null && typeof sourceId!=="string") ||
               (shotId!==null && typeof shotId!=="string"))
                throw new TypeError("Invalid weapon explosion parameters");
            if(occlusion && typeof Collision?.raycast!=="function")
                throw new Error("Explosion needs native line-of-sight query");
            const found=[];
            // Only actors opting in to health/armor participate in damage.
            // Prevent unlimited scene scans, sort by stable ID for replay.
            for(const actor of WeaponDamage.targets()) {
                if(actor.dead)continue;
                const scene=Scene.get(actor.index);
                if(!scene || !point(scene.position))continue;
                const dx=scene.position.x-position.x;
                const dy=scene.position.y-position.y;
                const dz=scene.position.z-position.z;
                const dist=Math.hypot(dx,dy,dz);
                if(dist>radius)continue;
                if(occlusion && dist>.005) {
                    const obstruction=Collision.raycast(position,scene.position);
                    if(obstruction && obstruction.index!==actor.index)continue;
                }
                found.push({actor,dist,vector:{x:dx,y:dy,z:dz}});
            }
            found.sort((a,b)=>a.actor.id.localeCompare(b.actor.id));
            const outcomes=[];
            for(const {actor,dist,vector} of found) {
                const fraction=Math.min(1,dist/radius);
                const amount=damage+(minimumDamage-damage)*fraction;
                const result=WeaponDamage.apply({
                    targetIndex:actor.index,damage:amount,sourceId,
                    bypassArmor,shotId:shotId===null?null:shotId+":"+actor.id
                });
                if(!result?.applied)continue;
                if(impulse>0 && dist>.005) {
                    try {
                        const mass=Scene.get(actor.index)?.mass;
                        if(Number(mass)>0)Physics.applyImpulse(actor.index,{
                            x:vector.x/dist*impulse*(1-fraction),
                            y:vector.y/dist*impulse*(1-fraction),
                            z:vector.z/dist*impulse*(1-fraction)
                        });
                    }catch(e){Logger.warn("[engine.weapon] Blast impulse: "+String(e));}
                }
                outcomes.push(Object.freeze({
                    id:actor.id,distance:dist,damage:amount,
                    healthDamage:result.healthDamage,
                    armorDamage:result.armorDamage,killed:result.killed
                }));
            }
            if(emitVfx) {
                try {VFX.explosions.emit({
                    position,radius:Math.min(radius,30),
                    intensity:Math.min(5,Math.max(.05,damage/100))
                });}
                catch(e){Logger.warn("[engine.weapon] Explosion VFX: "+String(e));}
            }
            return Object.freeze({position:Object.freeze({...position}),
                radius,hits:Object.freeze(outcomes)});
        }
    }
