// Reusable skeletal Player presentation, one authored mesh and one
// animation timeline across first- and third-person views.
class PlayerCharacterVisual extends Script {
    static #headYawLimit=.95;
    // One prefab, one entity identity and one animation timeline for all views.
    // First-person arm isolation is only a render presentation of this actor.
    #instance=null;
    #currentPrefab="";
    #ownsInstance=false;
    #inheritsPawnPose=false;
    #previousYaw=null;
    #lookYaw=0;
    #lookPitch=0;
    #lookTurn=null;
    #turnClips=[];
    #idleGroundedSeconds=0;
    #lastLook=null;
    #motion=null;
    #pawnId=null;
    #animations=new Map();
    #locomotionDirection=new LocomotionDirectionSelector();
    #activeBodyClip="";
    #activePlaybackRate=1;
    #graphEnabled=false;
    #graphReference="";
    #mode="";
    #stance="";
    #weaponReloadActive=false;
    #eventScope=null;

    get holder() {
        return this.#instance?.alive ? this.#instance : null;
    }

    #clearLook() {
        if(this.#lastLook && this.#instance?.alive)
            Scene.setLookDirection(this.#instance.root.index,null);
        this.#lastLook=null;
        this.#lookYaw=this.#lookPitch=0;
    }

    static #wrap(angle) {
        return Math.atan2(Math.sin(angle),Math.cos(angle));
    }

    static #viewYaw(angles) {
        return angles.yaw+(Math.cos(angles.pitch??0)<0?Math.PI:0);
    }

    #animatedLookHeading(previous,aimYaw,dt,triggerAngle,gait="idle") {
        let turn=this.#lookTurn;
        if(!turn) {
            // Physics/animation are not yet initialized in start() (dt=0).
            // Never schedule a turn before the first stable gameplay ticks.
            if(!(dt>0))return previous;
            const offset=PlayerCharacterVisual.#wrap(aimYaw-previous);
            if(Math.abs(offset)<=triggerAngle)return previous;
            const degrees=offset*180/Math.PI;
            let clip=null;
            let error=Infinity;
            for(const candidate of this.#turnClips) {
                const angle=candidate.turn.degrees;
                const movingClip=candidate.name.startsWith("turn_move_");
                // The transition clips include the next plant into walking
                // or running; stationary turns must never choose them.
                if(gait==="idle" && movingClip)continue;
                const preferred=gait==="sprint"?"run":gait;
                // Angle fidelity is more important than selecting a fast
                // but incorrect pivot. The previous +75 degree penalty for
                // an idle turn made a 45-degree request play a 90-degree
                // moving clip, visibly over-rotating the actor.
                const priority=gait==="idle"?(movingClip?1000:0):
                    candidate.name.endsWith("_"+preferred) && movingClip?0:
                    movingClip?6:8;
                const difference=Math.abs(degrees-angle)+priority;
                if(Math.sign(degrees)===Math.sign(angle) && difference<error) {
                    clip=candidate;
                    error=difference;
                }
            }
            // A rig without an authored turn-in-place animation must not
            // silently spin its feet on the floor. It can still look around.
            if(!clip)return previous;
            // A moving pivot must finish its authored footwork at gameplay
            // timescale. A 1.6s source clip at 1x would keep the body facing
            // the wrong way long after Jolt has completed its reversal.
            // Use the same playback rate for the clip and authored yaw curve.
            const moving=clip.name.startsWith("turn_move_");
            const rate=gait==="idle"?1:moving?
                Math.min(2.25,Math.max(1,clip.turn.finish/.80)):
                // At 30-60 degrees use the authored 45-degree foot pivot,
                // time-warped to the current moving-player cadence.
                Math.min(3.0,Math.max(1,clip.turn.finish/.95));
            this.#lookTurn={clip,from:previous,seconds:0,playing:false,rate};
            return previous;
        }
        // A turn animation request must reach the native scene before
        // motion is allowed to change the root; missing clips cannot
        // silently create an unanimated pivot.
        if(!turn.playing)return previous;

        const {degrees,begin,end,finish}=turn.clip.turn;
        turn.seconds+=Math.max(0,dt)*(turn.rate??1);
        // Rotate the actor only during the clip's authored stepping window:
        // feet reposition first, then the new heading settles before recovery.
        const phase=Math.max(0,Math.min(1,(turn.seconds-begin)/(end-begin)));
        const progress=phase*phase*(3-2*phase);
        const heading=PlayerCharacterVisual.#wrap(turn.from+degrees*Math.PI/180*progress);
        if(turn.seconds>=finish)this.#lookTurn=null;
        return heading;
    }

    #bodyHeading(sample,angles,armed,aiming,headLook,dt,reloading=false) {
        // A walking/running NPC or player must always face the measured
        // Jolt/NavMesh travel vector. Camera orbit, ADS and authored pivot
        // clips must not keep the root facing the previous direction.
        // Stationary turn-in-place animations remain available below.
        if(sample.gait!=="idle" && sample.speed>.05 &&
           Number.isFinite(sample.travelHeading)) {
            this.#lookTurn=null;
            this.#idleGroundedSeconds=0;
            // Endorphin already smooths this yaw and limits the offset
            // from physical travel to 45 degrees: no backpedal even on
            // abrupt 180-degree reversals.
            return sample.heading;
        }
        const previous=this.#previousYaw??sample.heading;
        const aimYaw=PlayerCharacterVisual.#viewYaw(angles);
        if(sample.phase==="braking") {
            // The physical body is still travelling along the old vector.
            // Keep the old heading and locomotion feet until Jolt has
            // reached the plant; never start a 180-degree pivot mid-skid.
            this.#lookTurn=null;
            return previous;
        }
        if(reloading) {
            // Reload body animation supersedes foot-turn clips. Never pivot
            // the scene root while the hands/feet play a different clip.
            this.#lookTurn=null;
            return previous;
        }
        const standing=sample.gait==="idle" && sample.state==="idle" && !sample.airborne;
        this.#idleGroundedSeconds=standing
            ? Math.min(.5,this.#idleGroundedSeconds+Math.max(0,Math.min(dt,.05)))
            : 0;
        if(standing) {
            // Never rotate a stationary character as an unanimated mesh.
            // Armed turns use the same footwork while the weapon/torso follow
            // the stance. A little hysteresis avoids repeated 45-degree steps
            // at the edge of the aiming envelope.
            const limit=armed?(aiming?.42:.70):PlayerCharacterVisual.#headYawLimit;
            const canTurn=(armed || headLook) &&
                (Math.abs(Math.cos(angles.pitch??0))>=.25 || Boolean(this.#lookTurn));
            if(canTurn && this.#turnClips.length &&
               (this.#lookTurn || this.#idleGroundedSeconds>=.24))
                return this.#animatedLookHeading(previous,aimYaw,dt,
                    limit+(armed?.12:0));
            this.#lookTurn=null;
            return previous;
        }

        // Ordinary locomotion follows actual displacement. While aiming,
        // however, the upper body stays aligned with the camera's target:
        // the lower body uses authored 45/90/backward gait clips to strafe.
        // Never force the entire torso to face a sideways movement key.
        // The same authored foot-turn clips own all large yaw changes.
        const locomoting=sample.gait!=="idle" && sample.state===sample.gait &&
            !sample.airborne;
        const facing=aiming?aimYaw:(sample.travelHeading??sample.heading);
        if((this.#lookTurn && !sample.airborne && sample.state===sample.gait) ||
           (locomoting && this.#turnClips.length))
            return this.#animatedLookHeading(previous,facing,dt,.48,
                sample.gait);
        this.#lookTurn=null;
        // The original female locomotion catalog may contain no authored
        // pivot/turn metadata. Previously this returned the OLD heading
        // forever: the Jolt Pawn moved forward/sideways while the visible
        // character and its pistol faced the old direction. The physics
        // heading is already smoothed and capped by Endorphin, so use it
        // whenever translational locomotion is active. ADS remains camera
        // facing; non-ADS follows the actual measured movement vector.
        if(locomoting)
            return aiming?aimYaw:sample.heading;
        return previous;
    }

    #directionalClip(gait,travelHeading,heading,states) {
        return this.#locomotionDirection.select(
            gait,travelHeading,heading,states,this.#animations);
    }

    #updateLook(angles,heading,dt) {
        if(typeof Scene.setLookDirection!=="function")return;
        const pitch=angles.pitch??0;
        const relativeYaw=PlayerCharacterVisual.#wrap(
            PlayerCharacterVisual.#viewYaw(angles)-heading);
        const clamp=(value,limit)=>Math.max(-limit,Math.min(limit,value));
        // Ease toward neutral at the back of a full camera orbit, where
        // the shortest direction would otherwise flip abruptly.
        const orbit=Math.min(1,Math.max(0,(Math.PI-Math.abs(relativeYaw))/(Math.PI/3)));
        const behind=orbit*orbit*(3-2*orbit);
        const horizontal=Math.min(1,Math.abs(Math.cos(pitch))/.25);
        // The first frame (including start()'s dt=0 pose) must not snap
        // the neck toward the camera. Apply the same time-based response on
        // every update and cap angular travel for abrupt aim changes.
        const seconds=Math.max(0,Math.min(dt,.05));
        const alpha=1-Math.exp(-seconds/.16);
        const approach=(current,target,maxRadiansPerSecond)=>{
            const maxStep=maxRadiansPerSecond*seconds;
            return current+Math.max(-maxStep,
                Math.min(maxStep,(target-current)*alpha));
        };
        this.#lookYaw=approach(this.#lookYaw,
            clamp(relativeYaw,PlayerCharacterVisual.#headYawLimit)*behind*horizontal,2.4);
        this.#lookPitch=approach(this.#lookPitch,
            clamp(Math.asin(Math.sin(pitch)),.56),1.8);
        const yaw=heading+this.#lookYaw;
        const xz=Math.cos(this.#lookPitch);
        const direction={x:Math.sin(yaw)*xz,y:Math.sin(this.#lookPitch),z:Math.cos(yaw)*xz};
        const before=this.#lastLook;
        if(!before || Math.hypot(direction.x-before.x,direction.y-before.y,direction.z-before.z)>.001) {
            if(Scene.setLookDirection(this.#instance.root.index,direction))
                this.#lastLook=direction;
        }
    }

    #update(dt=0) {
        const definition=Player.config?.character;
        if(!Player.enabled || Player.index<0 || !definition?.prefab) {
            this.#clearLook();
            this.#lookTurn=null;
            return;
        }
        const pawn=Scene.findPawn();
        if(!pawn) {
            this.#clearLook();
            this.#lookTurn=null;
            return;
        }
        const angles=Camera.angles();
        if(this.#instance?.alive && this.#currentPrefab!==definition.prefab) {
            if(!this.#ownsInstance)
                throw new Error("Cannot switch an authored skeletal visual");
            this.#clearLook();
            Scene.setVisualMode(this.#instance.root.index,"world");
            this.#instance.destroy();
            this.#instance=null;
            this.#ownsInstance=false;
            this.#currentPrefab="";
            Logger.info("[engine.character] visual switched to "+definition.prefab);
        }
        if(!this.#instance || !this.#instance.alive) {
            const visualName=definition.entityName??"SkeletalMesh";
            const authoredRecord=Scene.findByName(visualName);
            // Authored visual owns its identity; do not silently spawn a
            // duplicate when a shipped JS API bundle is out of date.
            if(authoredRecord && typeof Scene.handleByName!=="function")
                throw new Error("Missing Scene.handleByName for "+visualName);
            const authored=authoredRecord?Scene.handleByName(visualName):null;
            if(authoredRecord && !authored?.alive)
                throw new Error("Authored visual handle is unavailable: "+visualName);
            if(authored?.alive) {
                const root=authored;
                this.#instance={root,get alive(){return root.alive;}};
                this.#ownsInstance=false;
                this.#currentPrefab=definition.prefab;
                // Native Jolt already follows the Pawn for authored child
                // SkeletalMesh entities; do not write the same position again.
                this.#inheritsPawnPose=String(authoredRecord.parent)===
                    String(pawn.id);
            } else {
                // Backward compatibility with scenes without authored visuals.
                this.#instance=Factory.prefab(definition.prefab,{
                    position:pawn.position,
                    physics:"visual"
                });
                this.#ownsInstance=true;
                this.#currentPrefab=definition.prefab;
                this.#inheritsPawnPose=false;
            }
            const previousHeading=this.#previousYaw??this.#motion?.heading;
            this.#previousYaw=null;
            this.#lookTurn=null;
            this.#idleGroundedSeconds=0;
            this.#activeBodyClip="";
            this.#activePlaybackRate=1;
            this.#graphEnabled=false;
            this.#graphReference="";
            const samePawn=this.#pawnId===pawn.id;
            this.#motion=new Endorphin(definition.locomotion,definition.tuning,
                (samePawn ? previousHeading : undefined) ??
                definition.initialHeading ?? 0);
            this.#locomotionDirection.reset();
            this.#animations=new Map(definition.resources?.animations?.map(clip=>[clip.name,clip]));
            this.#turnClips=[...this.#animations.values()].filter(({turn})=>
                turn && [turn.degrees,turn.begin,turn.end,turn.finish].every(Number.isFinite) &&
                Math.abs(turn.degrees)>=15 && Math.abs(turn.degrees)<=180 &&
                turn.begin>=0 && turn.end>turn.begin && turn.finish>turn.end && turn.finish<=5);
            this.#pawnId=pawn.id;
            this.#mode="";
            this.#weaponReloadActive=false;
        }
        const mode=Camera.mode();
        // ADS is authored by the game's equipped-weapon profile, not
        // a special camera/character branch inside the renderer.
        // A Factory.weapon player controller is equipped independently of
        // the persistent WeaponInventory. Query both authoritative sources.
        const weaponController=WeaponController.activePlayer;
        const armed=Boolean(Player.inventory.weapons.equipped ||
            weaponController);
        // The live weapon controller owns the reload clock and cancellation.
        // Sample it every frame so manual and empty-magazine reloads behave
        // identically, regardless of which root script updated first.
        const reloading=armed && Boolean(weaponController?.reloading);
        const firstPerson=mode==="first_person";
        const aiming=firstPerson && armed && !reloading && Input.mouseDown(1);
        const motion=firstPerson && armed?WeaponEffects.viewMotion?.():null;
        const recoilBack=motion?.backMeters??0;
        const recoilArm=motion?.armImpulse??0;
        const viewState=mode+":"+Number(armed)+":"+Number(aiming)+":"+Number(reloading);
        // Quantize recoil before constructing a scene-graph payload.
        const presentationKey=viewState+":"+recoilBack.toFixed(4)+":"+recoilArm.toFixed(3);
        if(presentationKey!==this.#mode) {
            const weapon=aiming?Player.config.weapon:null;
            const presentation={
                ...definition.firstPersonViewmodel,
                ...(weapon?.enabled?weapon.grip?.aimDownSights:undefined),
                recoilBack,
                recoilArm,
                weaponReload:reloading
            };
            if(aiming)presentation.ads=true;
            // ADS changes the IK presentation but keeps the real skinned
            // body, camera, bone socket and weapon in one coordinate frame.
            Scene.setVisualMode(this.#instance.root.index,
                firstPerson ? "first_person_body" : "world",presentation);
            if(!this.#mode.startsWith(viewState+":"))
                Logger.info("[engine.viewmodel] mode="+mode+
                    " equipped="+Number(armed)+" ads="+Number(aiming));
            this.#mode=presentationKey;
        }
        // Keep the authored scene transform at the Pawn. FPS uses the full
        // original skinned body and pistol, with separate camera clearance.
        // Never teleport this visual or delete its head to fix self-occlusion.
        if(this.#pawnId!==pawn.id) {
            this.#clearLook();
            this.#pawnId=pawn.id;
            this.#previousYaw=null;
            this.#locomotionDirection.reset();
            this.#motion=new Endorphin(definition.locomotion,definition.tuning,
                definition.initialHeading ?? 0);
        }
        // A Jolt ragdoll owns the pose and momentum. Do not keep rotating
        // the visual or submitting gait/ADS IK clips while it is active.
        const ragdoll=Physics.ragdollState(pawn.id);
        if(ragdoll.active ||ragdoll.requested) {
            this.#clearLook();
            this.#lookTurn=null;
            return;
        }
        const physicsMotion=Player.motionState();
        const matchingPawn=!physicsMotion?.pawn || String(physicsMotion.pawn)===String(pawn.id);
        const sample=this.#motion.sample(pawn.position,dt,{
            motion:matchingPawn?physicsMotion:null
        });
        if(!this.#inheritsPawnPose)
            this.#instance.root.setPosition(pawn.position);
        const headLook=definition.headLook!==false;
        const heading=this.#bodyHeading(sample,angles,armed,aiming,headLook,dt,reloading);
        if(this.#previousYaw===null ||
           Math.abs(PlayerCharacterVisual.#wrap(heading-this.#previousYaw))>1e-5) {
            // Source-specific visual forward is normalized in the character
            // profile, while Endorphin and the Pawn always use world +Z.
            // A -Z authored mesh needs a 180 degree basis offset.
            // Horizontal yaw retains its sign: visual = 180 + heading.
            // Using 180 - heading mirrors left and right movement.
            // Generic +Z skeletons retain yawSign=1, yawOffset=0.
            const basis=definition.presentation??{};
            const yawSign=basis.yawSign??1;
            const offset=basis.yawOffsetDegrees??0;
            if((yawSign!==1 && yawSign!==-1) || !Number.isFinite(offset))
                throw new Error("Invalid character presentation yaw basis");
            this.#instance.root.setRotation({
                x:0,y:offset+yawSign*heading*180/Math.PI,z:0});
            this.#previousYaw=heading;
        }
        if(!headLook)this.#clearLook();
        else {
            // Unless actively sighting, track travel while locomoting.
            // Looking and facing converge on movement, but body yaw only
            // advances when an authored step animation is playing.
            const travelLook=sample.gait!=="idle" && sample.speed>.05 &&
                Number.isFinite(sample.travelHeading);
        // The look-at controller must not keep the head turned toward the
        // old camera orbit while the skeleton runs in the new direction.
        // Stationary look-around still uses authored bounded head tracking.
        if(travelLook) {
            this.#lookYaw=0;
            this.#lookPitch=0;
        }
            this.#updateLook(travelLook?{yaw:sample.travelHeading??sample.heading,pitch:0}:angles,
                heading,dt);
        }
        // Explicit project-owned weapon stance; attachment-driven IK uses
        // different FPS/TPS presentation targets without duplicating Abby.
        const stance=armed ?
            (firstPerson ? "armed_first_person_pistol" :
                "armed_third_person_pistol") : "unarmed";
        if(stance!==this.#stance) {
            this.#stance=stance;
            Logger.info("[Character] stance="+stance);
        }
        const {gait,state}=sample;
        const label=Endorphin.animationLabel(state,definition.states);
        const gaitLabel=Endorphin.animationLabel(gait,definition.states);
        const reloadState=definition.states?.weaponReload;
        const reloadClip=reloading?this.#animations.get(reloadState):null;
        if(reloadClip && !this.#weaponReloadActive)
            Logger.info("[engine.character] body weapon reload: "+reloadState);
        this.#weaponReloadActive=Boolean(reloadClip);
        const stateClip=this.#animations.get(label);
        const directional=state===gait
            ? this.#directionalClip(gait,sample.travelHeading??sample.heading,
                heading,definition.states) : null;
        const selected=reloadClip ?? this.#lookTurn?.clip ?? directional ?? stateClip ??
            this.#animations.get(gaitLabel) ??
            this.#animations.get(Endorphin.animationLabel("idle",definition.states));
        const clip=selected?selected.source+"@"+selected.clip:"";
        let playbackRate=this.#lookTurn?.clip===selected?(this.#lookTurn.rate??1):
            (reloadClip || (stateClip && state!==gait))?1:
            sample.playbackRate;
        if(!reloadClip && !this.#lookTurn && directional===selected && gait==="sprint") {
            const tuning=definition.locomotion??{};
            playbackRate=Math.max(.32,
                Math.min(tuning.maxPlaybackRate??1.5,sample.speed/Math.max(tuning.runSpeed??2.95,.1)));
        }
        // An authored turn transition must retain one immutable playback
        // clock even if an intermediate movement-state update momentarily
        // changes its ownership. Variable sprint rates otherwise repeatedly
        // restart the same 90/180 degree clip mid-footstep.
        const authoredTurn=this.#turnClips.find(candidate=>
            candidate.source===selected?.source && candidate.clip===selected?.clip);
        if(authoredTurn?.name.startsWith("turn_move_"))
            playbackRate=Math.min(2.25,Math.max(1,authoredTurn.turn.finish/.80));
        // An authored character may opt into true native 2D BlendSpace.
        // JavaScript supplies the velocity axes; C++ blends keyed YCD poses
        // and performs swing-foot stride correction. Turns, reloads and
        // airborne states retain their authored action clips.
        const graph=definition.resources?.locomotionGraph;
        const graphAllowed=Boolean(dt>0 && graph && !reloadClip && !this.#lookTurn &&
            !sample.airborne && state===gait);
        const visualId=this.#instance.root.index;
        if(graphAllowed) {
            if(!this.#graphEnabled || this.#graphReference!==graph) {
                Scene.setAnimationGraph(visualId,graph);
                this.#graphEnabled=true;
                this.#graphReference=graph;
            }
            const angle=PlayerCharacterVisual.#wrap(
                (sample.travelHeading??sample.heading)-heading);
            Scene.setAnimationGraphParameter(visualId,"localX",
                sample.speed*Math.sin(angle));
            Scene.setAnimationGraphParameter(visualId,"localZ",
                sample.speed*Math.cos(angle));
            this.#activeBodyClip="";
            return;
        }
        if(this.#graphEnabled) {
            Scene.setAnimationGraph(visualId,"");
            this.#graphEnabled=false;
            this.#graphReference="";
        }
        // Updating speed on the same clip retains its gait phase.
        if(clip && (clip!==this.#activeBodyClip ||
                    Math.abs(playbackRate-this.#activePlaybackRate)>0.03)) {
            try {
                // Native currently returns null for successful setAnimation,
                // but an explicit false is a rejected provider request.
                const accepted=Scene.playAnimation(
                    this.#instance.root.index,clip,playbackRate);
                if(accepted===false)
                    throw new Error("Native animation request rejected");
                if(this.#lookTurn?.clip===selected)
                    this.#lookTurn.playing=true;
                this.#activeBodyClip=clip;
                this.#activePlaybackRate=playbackRate;
            } catch(error) {
                if(this.#lookTurn?.clip!==selected)throw error;
                this.#lookTurn=null;
                Logger.warn("[engine.character] turn-in-place unavailable: "+String(error));
            }
        }
    }

    start() {
        this.#eventScope?.dispose();
        this.#eventScope=Events.scope();
        this.#eventScope.on("character.action",event=>{
            if(String(event.pawn)===String(this.#pawnId))
                this.#motion?.react(event);
        });
        this.#update();
    }
    update(dt) {
        if(!Player.paused && Number.isFinite(dt) && dt>=0 && dt<=0.5)
            this.#update(dt);
    }
    stop() {
        this.#eventScope?.dispose();
        this.#eventScope=null;
        this.#weaponReloadActive=false;
        this.#clearLook();
        if(this.#instance) {
            if(this.#instance.alive)
                Scene.setVisualMode(this.#instance.root.index,"world");
            if(this.#ownsInstance)this.#instance.destroy();
        }
        if(this.#graphEnabled && this.#instance?.alive)
            Scene.setAnimationGraph(this.#instance.root.index,"");
        this.#graphEnabled=false;
        this.#graphReference="";
        this.#instance=null;
        this.#currentPrefab="";
        this.#ownsInstance=false;
        this.#inheritsPawnPose=false;
        this.#previousYaw=null;
        this.#mode="";
        this.#motion=null;
        this.#pawnId=null;
        this.#animations.clear();
        this.#turnClips=[];
        this.#lookTurn=null;
        this.#idleGroundedSeconds=0;
        this.#activeBodyClip="";
        this.#activePlaybackRate=1;
        this.#stance="";
    }
    onDestroy() {
        // Also handles a failed start before the native "stop" event.
        this.stop();
    }
}
