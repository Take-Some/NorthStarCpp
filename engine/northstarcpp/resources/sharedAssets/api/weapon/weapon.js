    // duplicate firing cadence, YCD playback, recoil, VFX or brass spawning.
    class WeaponController extends Script {
        static #activePlayer=null;
        static get activePlayer() {
            const controller=WeaponController.#activePlayer;
            return controller?.equipped?controller:null;
        }
        #profileProvider;
        #holderProvider;
        #controlsProvider;
        #aimProvider;
        #playerDriven;
        #onHit;
        #weapon=null;
        #profile=null;
        #ammo=0;
        #reserve=0;
        #cooldown=0;
        #reloadRemaining=0;
        #reloadNotifyWaiting=false;
        #reloadNotifyAge=0;
        #animationNotifyRelease=null;
        #clipRemaining=0;
        #activeClip="";
        #attachedParent=-1;
        #attachmentMode="";
        #lastReload=false;
        #lastTrigger=false;
        #burstRemaining=0;
        #burstLockRemaining=0;
        #serial=0;
        #burstIndex=-1;
        #sinceShot=100;
        #missingSocketWarnings=0;
        #status="UNEQUIPPED";
        #hudView=null;
        #hudSignature="";

        constructor({profile=null,holder=null,controls=null,aim=null,onHit=null,
                     playerDriven=null}={}) {
            super();
            for(const [label,callback] of Object.entries({
                profile,holder,controls,aim,onHit
            })) {
                if(callback!==null && typeof callback!=="function")
                    throw new TypeError("WeaponController "+label+" must be a function");
            }
            this.#profileProvider=profile??(()=>Player.config?.weapon);
            this.#holderProvider=holder;
            this.#controlsProvider=controls;
            this.#aimProvider=aim;
            if(playerDriven!==null && typeof playerDriven!=="boolean")
                throw new TypeError("WeaponController playerDriven must be boolean");
            this.#playerDriven=playerDriven??(profile===null && controls===null);
            this.#onHit=onHit;
        }

        get equipped() { return Boolean(this.#weapon?.alive); }
        get ammo() { return this.#ammo; }
        get reserveAmmo() { return this.#reserve; }
        get reloading() {
            return this.#reloadRemaining>0 || this.#reloadNotifyWaiting;
        }
        get status() { return this.#status; }
        get weaponIndex() { return this.equipped?this.#weapon.root.index:-1; }

        #cue(name,variation=0,gain=1) {
            if(!this.#profile?.audio)return 0;
            const clip=name==="fire_body"?
                (this.#profile.fireCue??name):name;
            const volume=name==="fire_body"?
                gain*(this.#profile.fireGainScale??1):gain;
            try {return Audio.play({asset:this.#profile.audio,clip,variation,
                gain:volume});}
            catch(error) {
                Logger.warn("[engine.weapon] NAC "+name+": "+String(error));
                return 0;
            }
        }

        #animate(state,seconds=0) {
            const clips=this.#profile?.animations;
            if(!this.equipped || !clips?.dictionary || !clips[state])return false;
            const ref=clips.dictionary+"@"+clips[state];
            // Do not reset a one-frame idle clip on every update. A new
            // trigger still restarts p-fire so automatic fire stays animated.
            if(state==="idle" && this.#activeClip===ref)return true;
            try {
                Scene.playAnimation(this.weaponIndex,ref);
                this.#activeClip=ref;
                this.#clipRemaining=seconds;
                return true;
            } catch(error) {
                Logger.warn("[engine.weapon] YCD "+state+": "+String(error));
                return false;
            }
        }

        #hud() {
            const cfg=this.#profile;
            if(!cfg?.hudAsset)return;
            const signature=this.#ammo+":"+this.#reserve+":"+
                this.#status+":"+(this.reloading?"reload":"ready");
            if(signature===this.#hudSignature)return;
            this.#hudSignature=signature;
            try {
                if(!this.#hudView)
                    this.#hudView=UI.loadAsset(cfg.hudAsset,{
                        layer:cfg.hudLayer??"weapon"});
                this.#hudView.batch(()=>{
                    this.#hudView.setText("header",
                        String(cfg.displayName??"WEAPON").toUpperCase());
                    this.#hudView.setText("ammo",
                        String(this.#ammo).padStart(2,"0")+" / "+
                        String(this.#reserve).padStart(2,"0"));
                    this.#hudView.setText("state",
                        (this.reloading?"RELOADING":this.#status)+
                        (cfg.controlHint??(this.#playerDriven?
                          "   LMB FIRE  /  RMB AIM  /  R RELOAD":"")));
                });
                this.#hudView.mount();
            } catch(error) {
                Logger.warn("[engine.weapon] HUD: "+String(error));
            }
        }

        #follow() {
            if(!this.equipped || !this.#holderProvider)return;
            const holder=this.#holderProvider();
            const parent=holder?.alive?
                (holder.root?.index??holder.index??-1):-1;
            if(!Number.isSafeInteger(parent) || parent<0) {
                if(this.#attachedParent>=0) {
                    Scene.detachFromBone(this.weaponIndex);
                    this.#attachedParent=-1;
                    this.#attachmentMode="";
                }
                return;
            }
            // NPC attachments follow skeletal sockets, never the player's camera.
            const firstPerson=this.#playerDriven &&
                Camera.mode()==="first_person";
            // During reload, the pistol follows the actual animated wrist.
            // Source-keyed two-hand grips are in the same local space as
            // WeaponRight. In hip-fire the pistol must stay on that actual
            // socket; camera_forward would rotate it away from the fingers.
            // ADS remains camera aligned and uses two-wrist IK.
            const originalHip=firstPerson && !this.reloading &&
                this.#profile?.grip?.originalSourcePose===true &&
                !Input.mouseDown(1);
            const mode=firstPerson?(this.reloading?"fps_reload":
                originalHip?"fps_source":"fps"):"tps";
            if(parent===this.#attachedParent &&
               mode===this.#attachmentMode)return;
            if(this.#attachedParent>=0)
                Scene.detachFromBone(this.weaponIndex);
            const grip=this.#profile.grip;
            const authored=this.#profile.attachment;
            // Camera-forward establishes a new +Z view basis; the original
            // woman_base WeaponRight socket requires RY180 only in socket mode.
            const cameraAligned=mode==="fps";
            const bone=authored?.socket??grip.bone;
            const offset=authored?.positionOffset??grip.offset??{};
            const localRotation=cameraAligned?
                (authored?.adsRotationOffsetDegrees??
                 grip.firstPersonRotation??grip.rotation??{}):
                (authored?.rotationOffsetDegrees??grip.rotation??{});
            const presentation=this.#profile.presentation;
            const rotation={
                x:(localRotation.x??0)+(presentation?.pitchOffsetDegrees??0),
                y:(localRotation.y??0)+(presentation?.yawOffsetDegrees??0),
                z:(localRotation.z??0)+(presentation?.rollOffsetDegrees??0)
            };
            if(Object.values(rotation).some(v=>!Number.isFinite(v)||
               Math.abs(v)>360))
                throw new RangeError("Invalid weapon presentation rotation");
            if(authored?.socket && authored.socket!==grip.bone)
                throw new TypeError("Weapon grip and attachment socket mismatch");
            Scene.attachToBone(this.weaponIndex,parent,bone,offset,
                rotation,cameraAligned?"camera_forward":"socket");
            this.#attachedParent=parent;
            this.#attachmentMode=mode;
        }

        #recoil() {
            const r=this.#profile?.recoil??{};
            // Camera kick should not throw the iron sights off the target
            // as violently as an unaimed shot. All coefficients remain
            // weapon-authored; neither NPCs nor the renderer hardcode them.
            const ads=this.#playerDriven &&
                Camera.mode()==="first_person" && Input.mouseDown(1)?
                (r.aimDownSights??{}):{};
            // Deterministic multi-stage pattern, not per-shot random jitter.
            const pattern=r.shotPattern;
            const stage=Array.isArray(pattern)&&pattern.length?
                pattern[this.#burstIndex%pattern.length]:null;
            const pitchScale=stage?.pitchScale??1;
            const yawScale=stage?.yawScale??0;
            if(![pitchScale,yawScale].every(Number.isFinite) ||
               pitchScale<0 || pitchScale>3 || Math.abs(yawScale)>3)
                throw new RangeError("Invalid authored recoil pattern");
            const yawBase=ads.yawRadians??r.yawRadians??0;
            return {
                amplitude:ads.amplitude??r.amplitude??0.010,
                duration:ads.duration??r.duration??0.10,
                pitchRadians:(ads.pitchRadians??r.pitchRadians??0.045)*pitchScale,
                yawRadians:yawBase + yawScale*(r.patternYawRadians??0),
                recoverySeconds:ads.recoverySeconds??r.recoverySeconds??0.25,
                weaponBackMeters:ads.weaponBackMeters??r.weaponBackMeters??0,
                armImpulse:ads.armImpulse??r.armImpulse??0,
                snapSeconds:ads.snapSeconds??r.snapSeconds??.045,
                accentSeconds:ads.accentSeconds??r.accentSeconds??.035,
                settleSeconds:ads.settleSeconds??r.settleSeconds??.14,
                aftershock:ads.aftershock??r.aftershock??.18
            };
        }

        // The weapon asset's local +Z/+Y basis is authoritative for both
        // muzzle flash and ballistics. Never infer it from the camera pose.
        #muzzleDescriptor() {
            const cfg=this.#profile;
            const socket=cfg?.sockets?.muzzle;
            const label=socket?.forwardAxis??cfg?.presentation?.forwardAxis;
            const axes={
                "+X":{x:1,y:0,z:0},"-X":{x:-1,y:0,z:0},
                "+Y":{x:0,y:1,z:0},"-Y":{x:0,y:-1,z:0},
                "+Z":{x:0,y:0,z:1},"-Z":{x:0,y:0,z:-1}
            };
            if(label!==undefined && !Object.hasOwn(axes,label))
                throw new TypeError("Invalid weapon muzzle forwardAxis");
            return {
                muzzleLocal:socket?.position??cfg.muzzleLocal,
                barrelAxisLocal:label?axes[label]:
                    (cfg.barrelAxisLocal??{x:0,y:0,z:1})
            };
        }

        #fire() {
            const {muzzleLocal,barrelAxisLocal}=this.#muzzleDescriptor();
            if(this.#ammo<=0) {
                this.#status="EMPTY";
                this.#cooldown=0.24;
                this.#cue("empty");
                this.#animate("empty",0.167);
                this.#hud();
                return false;
            }
            // Every conventional firearm inherits a shared casing ejection
            // port when no precision chamber socket is authored.
            const ejectionLocal=typeof WeaponEffects.resolveEjectionLocal==="function"?
                WeaponEffects.resolveEjectionLocal(this.#profile):
                (this.#profile.emitCasing===false?null:
                    this.#profile.ejectionLocal??null);
            // Non-hitscan ammunition requires a real native physics provider.
            // Provider absence/failure cannot consume a round or make a fake hit.
            let physicalProjectile=null;
            if(this.#profile.projectileType &&
               this.#profile.projectileType!=="hitscan") {
                const holder=this.#holderProvider?.();
                const ownerIndex=this.#playerDriven && Player.index>=0?
                    Player.index:(holder?.alive?
                        (holder.root?.index??holder.index??-1):-1);
                const declaredAim=this.#aimProvider?.()?.direction??null;
                let aimDirection=declaredAim;
                if(!aimDirection && this.#playerDriven &&
                   Camera.mode()==="first_person") {
                    const {yaw,pitch}=Camera.angles();
                    aimDirection={x:Math.sin(yaw)*Math.cos(pitch),
                        y:Math.sin(pitch),z:Math.cos(yaw)*Math.cos(pitch)};
                }
                try {
                    physicalProjectile=WeaponProjectiles.launch({
                        type:this.#profile.projectileType,
                        weaponIndex:this.weaponIndex,
                        muzzleLocal,
                        barrelAxisLocal,
                        ejectionLocal,
                        ownerIndex,aimDirection
                    });
                }catch(error) {
                    Logger.warn("[engine.weapon] Projectile: "+String(error));
                    return false;
                }
            }
            let shot=physicalProjectile;
            const holder=this.#holderProvider?.();
            const ownerIndex=this.#playerDriven && Player.index>=0?
                Player.index:(holder?.alive?
                    (holder.root?.index??holder.index??-1):-1);
            if(!physicalProjectile) {
                const aim=this.#aimProvider?.()??{};
                try {
                    shot=WeaponBallistics.solve({
                        weaponIndex:this.weaponIndex,
                        muzzleLocal,
                        ejectionLocal,
                        barrelAxisLocal,
                        range:this.#profile.range,
                        radius:this.#profile.sweepRadius,
                        adsRadius:this.#profile.aimSweepRadius??0.006,
                        spreadDegrees:this.#playerDriven &&
                            Camera.mode()==="first_person" && Input.mouseDown(1)?
                            (this.#profile.aimAccuracyDegrees??0):
                            (this.#profile.accuracyDegrees??0),
                        shotSerial:this.#serial+1,
                        eye:aim.eye??null,
                        aimDirection:aim.direction??null,
                        mode:aim.mode??(this.#playerDriven?"auto":"barrel"),
                        ignoreIndex:ownerIndex
                    });
                } catch(error) {
                    Logger.warn("[engine.weapon] Ballistics: "+String(error));
                }
                if(!shot) {
                    ++this.#missingSocketWarnings;
                    if(this.#missingSocketWarnings<=3 ||
                       this.#missingSocketWarnings%60===0)
                        Logger.warn("[engine.weapon] Shot deferred: no valid "+
                            "muzzle socket or physics solution");
                    return false;
                }
                this.#missingSocketWarnings=0;
            }
            // At this point a provider-authoritative shot exists.
            --this.#ammo;
            ++this.#serial;
            this.#burstIndex=this.#sinceShot>.36?0:this.#burstIndex+1;
            this.#sinceShot=0;
            this.#cooldown=1/this.#profile.roundsPerSecond;
            this.#status="FIRED";
            this.#animate("fire",this.#profile.fireAnimationSeconds??0.17);
            this.#cue("fire_body",0,this.#profile.fireGain??1);
            // Only the locally owned camera receives kick by default.
            // World NPC weapons still emit VFX, damage and physical casings.
            const cameraRecoil=this.#profile.cameraRecoil??this.#playerDriven;
            if(shot) {
                try {
                    const visual=WeaponEffects.fire({
                        shot,
                        casingType:this.#profile.casingType??"pistol",
                        casingPrefab:this.#profile.casingPrefab??null,
                        shellImpulse:this.#profile.shellImpulse??1,
                        casingAudio:this.#profile.casingAudio??
                            this.#profile.audio??null,
                        casingMaterial:this.#profile.casingMaterial??
                            {friction:.30,restitution:.42},
                        emitCasing:this.#profile.emitCasing??true,
                        emitMuzzleFlash:this.#profile.emitMuzzleFlash??true,
                        recoil:cameraRecoil?this.#recoil():null
                    });
                    if(visual.casingFailed)
                        Logger.warn("[engine.weapon] Fired without casing: "+
                            "physics body/port/prefab unavailable");
                } catch(error) {
                    Logger.warn("[engine.weapon] Effects: "+String(error));
                    if(cameraRecoil)WeaponEffects.kick(this.#recoil());
                }
            }
            if(shot?.hit && !shot.blocked && shot.hit.index!==ownerIndex) {
                const target=shot.hit.index>=0?Scene.get(shot.hit.index):null;
                if(target && Number(target.mass)>0 &&
                   Number.isFinite(this.#profile.impactImpulse)) {
                    const direction=shot.direction;
                    Physics.applyImpulse(shot.hit.index,{
                        x:direction.x*this.#profile.impactImpulse,
                        y:direction.y*this.#profile.impactImpulse,
                        z:direction.z*this.#profile.impactImpulse
                    });
                }
                this.#status="HIT";
                // Damage modifiers/falloff produce authoritative hit
                // metadata; the game still owns armor and health policy.
                let impact=null;
                try {
                    if(shot.shotRay &&
                       typeof WeaponBallistics.impact==="function") {
                        impact=WeaponBallistics.impact({
                            shot,damage:this.#profile.damage??0,
                            minimumDamage:this.#profile.minimumDamage??0,
                            damageFalloffStart:this.#profile.damageFalloffStart??null,
                            damageFalloffEnd:this.#profile.damageFalloffEnd??null
                        });
                    }
                } catch(error) {
                        Logger.warn("[engine.weapon] Invalid impact sample: "+
                        String(error));
                }
                let damageResult=null;
                // Optional hit receivers are keyed by verified stable scene
                // IDs. Unregistered world props keep ordinary impact physics.
                if(impact && typeof WeaponDamage!=="undefined") {
                    try {
                        const source=ownerIndex>=0?Scene.get(ownerIndex):null;
                        damageResult=WeaponDamage.apply({
                            targetIndex:shot.hit.index,damage:impact.damage,
                            sourceId:source?.id?String(source.id):null,
                            shotId:(source?.id??"world")+":"+
                                this.weaponIndex+":"+this.#serial
                        });
                    }catch(error) {
                        Logger.warn("[engine.weapon] Damage receiver: "+String(error));
                    }
                }
                this.#onHit?.({hit:shot.hit,shot,target,weapon:this,
                    impact,damage:impact?.damage??0,
                    damageResult,distance:impact?.distance??null});
            }
            this.#hud();
            return true;
        }

        /** Explicit fire for AI, cinematic sequences and scripted turrets. */
        fire() {
            if(!this.equipped || this.reloading || this.#cooldown>0)return false;
            return this.#fire()!==false;
        }

        reload() {
            if(!this.equipped || this.reloading ||
               this.#ammo>=this.#profile.magazineSize ||
               this.#reserve<=0)return false;
            this.#reloadRemaining=this.#profile.reloadSeconds;
            this.#reloadNotifyWaiting=this.#profile.reloadCommit==="notify";
            this.#reloadNotifyAge=0;
            this.#burstRemaining=0; // A reload cancels the active burst.
            this.#status="RELOADING";
            this.#cue("reload");
            this.#animate("reload",this.#reloadRemaining);
            this.#hud();
            return true;
        }

        /**
         * Commit a magazine only at an actual animation event, never at
         * an estimated progress percentage. The playback may finish later.
         */
        notifyAnimation(name) {
            if(name!=="magazine_inserted" || !this.equipped ||
               !this.#reloadNotifyWaiting)return false;
            this.#reloadNotifyWaiting=false;
            const loaded=Math.min(
                this.#profile.magazineSize-this.#ammo,this.#reserve);
            this.#ammo+=loaded;this.#reserve-=loaded;
            if(this.#reloadRemaining===0) {
                this.#status="READY";
                this.#animate("idle");
            }
            this.#hud();
            return true;
        }

        /** Cancel an interrupted animation without refilling the magazine. */
        cancelReload() {
            if(!this.equipped || !this.reloading)return false;
            this.#reloadRemaining=0;
            this.#reloadNotifyWaiting=false;
            this.#reloadNotifyAge=0;
            this.#clipRemaining=0;
            this.#activeClip="";
            this.#status="READY";
            this.#animate("idle");
            this.#hud();
            return true;
        }

        /**
         * Atomic in-place stat update for attached weapons. Reuses the live
         * prefab and socket; never duplicates weapon geometry or resets its
         * shot/cooldown timeline. Prefab/socket changes require unequip.
         */
        reconfigure(cfg) {
            if(!this.equipped || !this.#profile)
                throw new Error("Cannot reconfigure an unequipped weapon");
            if(!cfg?.enabled || cfg.prefab!==this.#profile.prefab ||
               cfg.grip?.bone!==this.#profile.grip?.bone)
                throw new Error("Reconfigure cannot replace the equipped prefab/socket");
            for(const key of ["magazineSize","roundsPerSecond",
                               "reloadSeconds","range","sweepRadius"]) {
                if(!Number.isFinite(cfg[key]) || cfg[key]<=0)
                    throw new RangeError("Invalid updated weapon stat: "+key);
            }
            if(!Number.isSafeInteger(cfg.magazineSize) ||
               cfg.magazineSize>10000 ||
               !Number.isSafeInteger(cfg.initialAmmo) ||
               cfg.initialAmmo<0 || cfg.initialAmmo>cfg.magazineSize ||
               !Number.isSafeInteger(cfg.reserveAmmo) || cfg.reserveAmmo<0 ||
               !["semi","auto","burst"].includes(cfg.fireMode??"semi"))
                throw new RangeError("Invalid reconfigured weapon ammunition");
            for(const key of ["damage","minimumDamage","accuracyDegrees",
                               "aimAccuracyDegrees","damageFalloffStart",
                               "damageFalloffEnd","burstCooldownSeconds"]) {
                if(cfg[key]!==undefined &&
                   (!Number.isFinite(cfg[key]) || cfg[key]<0))
                    throw new RangeError("Invalid reconfigured weapon stat: "+key);
            }
            if((cfg.damage??0)>1000000 ||
               (cfg.minimumDamage??0)>(cfg.damage??0) ||
               (cfg.accuracyDegrees??0)>20 ||
               (cfg.aimAccuracyDegrees??0)>(cfg.accuracyDegrees??0) ||
               (cfg.burstCooldownSeconds??0)>30 ||
               (cfg.damageFalloffStart!==undefined &&
                cfg.damageFalloffStart>=cfg.range) ||
               (cfg.damageFalloffEnd!==undefined &&
                (cfg.damageFalloffEnd>cfg.range ||
                 cfg.damageFalloffEnd<=(cfg.damageFalloffStart??0))) ||
               (cfg.fireMode==="burst" &&
                (!Number.isSafeInteger(cfg.burstSize??3) ||
                 (cfg.burstSize??3)<2 || (cfg.burstSize??3)>32)))
                throw new RangeError("Invalid reconfigured combat statistics");
            if(!["timer","notify"].includes(cfg.reloadCommit??"timer"))
                throw new RangeError("Invalid reconfigured reload mode");
            if((cfg.fireGainScale??1)<0 ||
               !Number.isFinite(cfg.fireGainScale??1) ||
               (cfg.fireGainScale??1)>2)
                throw new RangeError("Invalid reconfigured fire gain");
            // No model respawn, no reset of recoil, shot serial or camera.
            this.#profile=cfg;
            this.#ammo=cfg.initialAmmo;
            this.#reserve=cfg.reserveAmmo;
            this.#hudSignature="";
            this.#hud();
            return true;
        }

        start() {
            const cfg=this.#profileProvider();
            if(!cfg?.enabled)return;
            // Legacy player-owned controllers still require possession.
            // Explicit profiles/holders may belong to an NPC or a free object.
            if(this.#playerDriven && !this.#holderProvider &&
               (Player.index<0 || !Player.entityId))
                throw new Error("Player weapon requires a possessed Pawn");
            for(const key of ["magazineSize","roundsPerSecond",
                               "reloadSeconds","range","sweepRadius"]) {
                if(!Number.isFinite(cfg[key]) || cfg[key]<=0)
                    throw new RangeError("Invalid weapon profile: "+key);
            }
            if(!Number.isSafeInteger(cfg.magazineSize) ||
               !Number.isSafeInteger(cfg.reserveAmmo) || cfg.reserveAmmo<0 ||
               !["semi","auto","burst"].includes(cfg.fireMode??"semi") ||
               (cfg.fireMode==="burst" &&
                (!Number.isSafeInteger(cfg.burstSize??3) ||
                 (cfg.burstSize??3)<2 || (cfg.burstSize??3)>32)) ||
               (cfg.initialAmmo!==undefined &&
                (!Number.isSafeInteger(cfg.initialAmmo) ||
                 cfg.initialAmmo<0 || cfg.initialAmmo>cfg.magazineSize)))
                throw new RangeError("Weapon magazine, reserve or fireMode invalid");
            if(typeof cfg.prefab!=="string" || !cfg.prefab ||
               (this.#holderProvider && !cfg.grip?.bone) ||
               !cfg.muzzleLocal)
                throw new TypeError("Weapon profile requires prefab, muzzleLocal and "+
                    "grip for attached weapons");
            for(const key of ["damage","minimumDamage","accuracyDegrees",
                               "aimAccuracyDegrees","damageFalloffStart",
                               "damageFalloffEnd"]) {
                if(cfg[key]!==undefined &&
                   (!Number.isFinite(cfg[key]) || cfg[key]<0))
                    throw new RangeError("Invalid weapon profile: "+key);
            }
            if((cfg.damage??0)>1000000 ||
               (cfg.minimumDamage??0)>(cfg.damage??0) ||
               (cfg.accuracyDegrees??0)>20 ||
               (cfg.aimAccuracyDegrees??0)>(cfg.accuracyDegrees??0) ||
               (cfg.damageFalloffStart!==undefined &&
                cfg.damageFalloffStart>=cfg.range) ||
               (cfg.damageFalloffEnd!==undefined &&
                (cfg.damageFalloffEnd>cfg.range ||
                 cfg.damageFalloffEnd<=(cfg.damageFalloffStart??0))))
                throw new RangeError("Invalid weapon combat statistics");
            if(!["timer","notify"].includes(cfg.reloadCommit??"timer"))
                throw new RangeError("Invalid reload commit mode");
            if(cfg.burstCooldownSeconds!==undefined &&
               (!Number.isFinite(cfg.burstCooldownSeconds) ||
                cfg.burstCooldownSeconds<0 ||
                cfg.burstCooldownSeconds>30))
                throw new RangeError("Invalid weapon burst cooldown");
            // Mockable/replaceable effects providers may omit this optional
            // SDK helper; the built-in provider always supplies it.
            if(typeof WeaponEffects.resolveEjectionLocal==="function")
                WeaponEffects.resolveEjectionLocal(cfg);
            this.#profile=cfg;
            this.#ammo=cfg.initialAmmo??cfg.magazineSize;
            this.#reserve=cfg.reserveAmmo;
            this.#cooldown=this.#reloadRemaining=this.#clipRemaining=0;
            this.#reloadNotifyWaiting=false;
            this.#reloadNotifyAge=0;
            this.#activeClip=this.#hudSignature="";
            this.#serial=0;
            this.#burstIndex=-1;
            this.#burstRemaining=0;
            this.#burstLockRemaining=0;
            this.#sinceShot=100;
            this.#missingSocketWarnings=0;
            this.#lastReload=this.#lastTrigger=false;
            this.#attachedParent=-1;
            this.#attachmentMode="";
            const holder=this.#holderProvider?.();
            const holderIndex=holder?.alive?
                (holder.root?.index??holder.index??-1):-1;
            const position=cfg.position??holder?.root?.snapshot?.position??
                holder?.snapshot?.position??
                (holderIndex>=0?Scene.get(holderIndex)?.position:null)??
                (this.#playerDriven && Player.index>=0?Player.eye():null);
            if(!position)throw new Error(
                "World weapon requires profile.position or a living holder");
            Contracts.vector(position,"Weapon spawn position");
            // Equipped visual is socket-driven: physical world prefab keeps real mass.
            this.#weapon=Factory.prefab(cfg.prefab,{
                position,physics:"visual"});
            if(cfg.reloadCommit==="notify" && typeof Events!=="undefined") {
                // Native Animation Graph can publish this typed event at the
                // real YCD marker. No timer pretends to be that marker.
                this.#animationNotifyRelease=Events.on("animation.notify",data=>{
                    if(data?.entityIndex===this.weaponIndex &&
                       data?.name==="magazine_inserted")
                        this.notifyAnimation(data.name);
                });
            }
            this.#follow();
            this.#animate("idle");
            this.#cue("equip");
            if(this.#playerDriven)WeaponController.#activePlayer=this;
            this.#status="READY";
            this.#hud();
            Logger.info("[engine.weapon] Equipped "+
                String(cfg.displayName??cfg.prefab));
        }

        update(dt) {
            if(!this.equipped || Player.paused ||
               !Number.isFinite(dt) || dt<0 || dt>0.5)return;
            this.#follow();
            this.#sinceShot=Math.min(100,this.#sinceShot+dt);
            WeaponEffects.advanceMotion?.(dt);
            // Contact dispatch is owned by Physics, once per engine tick.
            if(this.#clipRemaining>0 && !this.reloading) {
                this.#clipRemaining=Math.max(0,this.#clipRemaining-dt);
                if(this.#clipRemaining===0)this.#animate("idle");
            }
            this.#cooldown=Math.max(0,this.#cooldown-dt);
            this.#burstLockRemaining=Math.max(0,
                this.#burstLockRemaining-dt);
            const wasReloading=this.reloading;
            this.#reloadRemaining=Math.max(0,this.#reloadRemaining-dt);
            if(this.#reloadNotifyWaiting) {
                this.#reloadNotifyAge+=dt;
                    if(this.#reloadNotifyAge>
                   this.#profile.reloadSeconds+2) {
                    Logger.warn("[engine.weapon] Reload notify timeout: "+
                        "magazine_inserted was not received");
                    this.cancelReload();
                }
            }
            if(wasReloading && !this.reloading) {
                if(this.#profile.reloadCommit!=="notify") {
                    const loaded=Math.min(
                        this.#profile.magazineSize-this.#ammo,this.#reserve);
                    this.#ammo+=loaded;
                    this.#reserve-=loaded;
                }
                this.#status="READY";
                this.#animate("idle");
                this.#hud();
            }
            const controls=this.#controlsProvider?
                Contracts.options(this.#controlsProvider(),"Weapon controls"):
                (this.#playerDriven?
                 {reload:Input.isDown(NorthStar.modules.engine.Keys.R),
                  trigger:Input.mouseDown(0)}:
                 {reload:false,trigger:false});
            if(typeof controls.reload!=="boolean" ||
               typeof controls.trigger!=="boolean")
                throw new TypeError("Weapon controls require boolean trigger/reload");
            const reloadDown=controls.reload;
            if(reloadDown && !this.#lastReload)this.reload();
            this.#lastReload=reloadDown;
            const trigger=controls.trigger;
            if(trigger && !this.#lastTrigger && !this.#ammo &&
               this.#reserve>0)this.reload();
            const mode=this.#profile.fireMode??"semi";
            if(mode==="burst" && trigger && !this.#lastTrigger &&
               this.#burstRemaining===0 && this.#burstLockRemaining<=0)
                this.#burstRemaining=this.#profile.burstSize??3;
            if(mode==="burst") {
                if(this.#burstRemaining && !this.reloading &&
                   this.#cooldown<=0 && this.#ammo>0) {
                    if(this.fire()) {
                        --this.#burstRemaining;
                        if(this.#burstRemaining===0)
                            this.#burstLockRemaining=
                                this.#profile.burstCooldownSeconds??0;
                    }
                }
                if(!this.#ammo)this.#burstRemaining=0;
            }else if(trigger && !this.reloading && this.#cooldown<=0 &&
                     (mode==="auto" || !this.#lastTrigger))this.fire();
            this.#lastTrigger=trigger;
        }

        stop() {
            if(this.#animationNotifyRelease) {
                this.#animationNotifyRelease();
                this.#animationNotifyRelease=null;
            }
            this.#reloadNotifyWaiting=false;
            this.#reloadNotifyAge=0;
            this.#reloadRemaining=0;
            if(this.#weapon) {
                if(this.#attachedParent>=0 && this.#weapon.alive)
                    Scene.detachFromBone(this.#weapon.root.index);
                if(this.#weapon.alive)this.#weapon.destroy();
                this.#weapon=null;
            }
            this.#hudView?.dispose();
            this.#hudView=null;
            this.#hudSignature="";
            this.#attachedParent=-1;
            this.#attachmentMode="";
            this.#profile=null;
            this.#burstIndex=-1;
            this.#burstRemaining=0;
            this.#burstLockRemaining=0;
            this.#sinceShot=100;
            this.#missingSocketWarnings=0;
            WeaponEffects.resetMotion?.();
            if(WeaponController.#activePlayer===this)
                WeaponController.#activePlayer=null;
            this.#status="UNEQUIPPED";
        }
    }
