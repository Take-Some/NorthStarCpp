    // Engine weather sound: recorded NAC only. SkyEnvironment is authoritative.
    // Deliberately no oscillator, randomized PCM or procedural static fallback.
    class SkyWeatherAudio {
        static #asset="audio/weather/weather.nac";
        static #thunderAsset="audio/weather/thunder_field_cc0.nac";
        static #installed=false;
        static #enabled=true;
        static #unsub=null;
        static #onStop=null;
        static #unavailable=false;
        static #warned=false;
        static #seconds=0;
        static #sampleAt=0;
        static #lastMixAt=0;
        static #sequence=0;
        static #lastFlash=0;
        static #lastThunderAt=-100;
        static #lastStrikeId=0;
        static #seenStrikes=new Set();
        static #lastPropagation=null;
        static #lastListener=null;
        static #pending=[];
        static #wind={
            clips:[{name:"wind_gust",duration:9.102}],
            voice:null,tail:null,started:0,next:0,blend:0,sequence:0,gain:0,
            overlap:1.25
        };
        static #rain={
            clips:[
                {name:"weather_06B8CE61",duration:6.739},
                {name:"weather_11E5A7BB",duration:6.739}
            ],
            voice:null,tail:null,started:0,next:0,blend:0,sequence:0,gain:0,
            overlap:1.15
        };
        static #listener=Object.freeze({wind:0,rain:0,lightning:0});
        static install() {
            if(this.#installed)return true;
            if(!Events.available())return false;
            this.#unsub=Events.on("update",dt=>this.#update(dt));
            this.#onStop=Events.on("stop",()=>this.uninstall());
            this.#installed=true;
            return true;
        }
        static uninstall() {
            if(this.#unsub){this.#unsub();this.#unsub=null;}
            if(this.#onStop){this.#onStop();this.#onStop=null;}
            this.#installed=false;
            this.#stop(this.#wind);
            this.#stop(this.#rain);
            this.#pending.length=0;
            this.#seconds=0;
            this.#sampleAt=0;
            this.#lastMixAt=0;
            this.#lastFlash=0;
            this.#lastThunderAt=-100;
            this.#lastStrikeId=0;
            this.#seenStrikes.clear();
            this.#lastPropagation=null;
            this.#lastListener=null;
            this.#unavailable=false;
            this.#warned=false;
        }
        static enable(value=true) {
            if(typeof value!=="boolean")
                throw new TypeError("SkyWeatherAudio.enable expects boolean");
            this.#enabled=value;
            if(!value){
                this.#stop(this.#wind);
                this.#stop(this.#rain);
                this.#pending.length=0;
            }
            return value;
        }
        static status() {
            let supported=false;
            try {supported=Audio.supportsVoices();}
            catch(_error){}
            return Object.freeze({
                installed:this.#installed,enabled:this.#enabled,
                available:!this.#unavailable&&supported,
                asset:this.#asset,wind:this.#wind.gain,rain:this.#rain.gain,
                pendingThunder:this.#pending.length,
                lastStrikeId:this.#lastStrikeId,
                lastPropagation:this.#lastPropagation,
                windPlaying:!!this.#wind.voice,
                rainPlaying:!!this.#rain.voice,
                activeAmbientVoices:Number(!!this.#wind.voice)+
                    Number(!!this.#wind.tail)+Number(!!this.#rain.voice)+
                    Number(!!this.#rain.tail),
                recordedOnly:true,proceduralNoise:false
            });
        }
        static #clamp(value) {
            return Math.max(0,Math.min(1,value));
        }
        static #stopVoice(voice) {
            if(voice)try{voice.stop();}catch(_error){}
        }
        static #stop(channel) {
            this.#stopVoice(channel.voice);
            this.#stopVoice(channel.tail);
            channel.voice=channel.tail=null;
            channel.started=channel.next=channel.blend=channel.gain=0;
        }
        static #play(clip,gain,asset=this.#asset,position=null) {
            // No locationless weather audio from anonymous ambience.
            if(!position)return null;
            if(this.#unavailable)return null;
            try {
                if(!Audio.supportsVoices())return null;
                return Audio.playVoice({asset,clip,gain,position,
                    spatialProfile:asset===this.#thunderAsset?"long_range":"default"});
            }catch(error) {
                // Do not fill missing licensed recordings with white noise.
                this.#unavailable=true;
                if(!this.#warned){
                    this.#warned=true;
                    try{Logger.warn("SkyWeatherAudio recorded bank unavailable: "+
                        String(error));}catch(_ignored){}
                }
                this.#stop(this.#wind);
                this.#stop(this.#rain);
                this.#pending.length=0;
                return null;
            }
        }
        static #isPoint(p) {
            return p && [p.x,p.y,p.z].every(Number.isFinite);
        }
        static #listenerPosition(state) {
            let p=null;
            try {
                if(typeof Player!=="undefined")p=Player.eye();
            }catch(_error){}
            if(!this.#isPoint(p)) {
                try {
                    if(typeof Camera!=="undefined")
                        p=Camera.activeShot()?.position??null;
                }catch(_error){}
            }
            // Never substitute world origin for an unknown listener.
            if(!this.#isPoint(p))return null;
            this.#lastListener={x:p.x,y:p.y,z:p.z};
            try {if(typeof Sky.setObserver==="function")Sky.setObserver(p);}
            catch(_error){}
            try {
                if(typeof Audio.setListener==="function") {
                    let angles=null;
                    try {
                        angles=Camera.activeShot?.()??Camera.angles?.()??null;
                    }catch(_error){}
                    const yaw=Number.isFinite(angles?.yaw)?angles.yaw:0;
                    const pitch=Number.isFinite(angles?.pitch)?angles.pitch:0;
                    const sy=Math.sin(yaw),cy=Math.cos(yaw);
                    const sp=Math.sin(pitch),cp=Math.cos(pitch);
                    const forward={x:sy*cp,y:sp,z:cy*cp};
                    const up={x:-sy*sp,y:cp,z:-cy*sp};
                    Audio.setListener(p,forward,up);
                }
            }catch(_error){}
            return p;
        }
        static #registerThunder(strike,listener,state) {
            if(!strike || !Number.isSafeInteger(strike.id) || strike.id<1 ||
               !this.#isPoint(strike.position) || !this.#isPoint(listener))
                return;
            let wind=null;
            try {
                const vector=Sky.windAt(listener);
                if([vector.xMps,vector.zMps].every(Number.isFinite))
                    wind={x:vector.xMps,y:Number.isFinite(vector.yMps)?vector.yMps:0,z:vector.zMps};
            }catch(_error){}
            try {
                const temperatureCelsius=Number.isFinite(state.airTemperatureCelsius)?
                    state.airTemperatureCelsius:20;
                const measured=SkyThunderAcoustics.propagation(
                    strike.position,listener,{temperatureCelsius,wind});
                // Sound originates at the strike point; native spatial audio
                // applies direction/distance. No duplicate distance attenuation.
                this.#pending.push({
                    at:this.#seconds+(
                        Number.isFinite(state.worldSeconds) &&
                        Number.isFinite(strike.timeSeconds) ?
                        Math.max(0,strike.timeSeconds+
                            measured.delaySeconds-state.worldSeconds) :
                        measured.delaySeconds),
                    asset:this.#thunderAsset,clip:"thunder_clap",
                    position:{...strike.position},
                    gain:.24*(1-this.#clamp(Number(state.interiorInfluence)||0)*.85)
                });
                // Keep distinct flashes even if 2 strikes occur close together.
                // Do not discard earlier thunder because another cell fired.
                this.#lastPropagation={
                    strikeId:strike.id,distanceMeters:measured.distanceMeters,
                    soundSpeedMps:measured.speedMetersPerSecond,
                    delaySeconds:measured.delaySeconds
                };
            } catch(error) {
                try{Logger.warn("SkyWeatherAudio thunder propagation: "+error);}
                catch(_ignored){}
            }
        }
        static #newLoop(channel) {
            const item=channel.clips[channel.sequence%channel.clips.length];
            const voice=this.#play(item.name,0);
            if(!voice)return null;
            channel.sequence++;
            return {voice,duration:item.duration};
        }
        static #ambience(channel,wanted,elapsed) {
            const smoothing=1-Math.exp(-Math.max(0,elapsed)*1.35);
            channel.gain+= (this.#clamp(wanted)-channel.gain)*smoothing;
            if(channel.gain<.003 && wanted<.003) {
                if(channel.voice||channel.tail)this.#stop(channel);
                return;
            }
            const now=this.#seconds;
            if(!channel.voice) {
                const item=this.#newLoop(channel);
                if(!item)return;
                channel.voice=item.voice;
                channel.blend=channel.started=now;
                channel.next=now+Math.max(channel.overlap+.20,
                    item.duration-channel.overlap);
            } else if(now>=channel.next && !channel.tail) {
                // Two recorded voices crossfade over their natural seam.
                // Never abruptly stop and restart a short weather recording.
                const item=this.#newLoop(channel);
                if(item) {
                    channel.tail=channel.voice;
                    channel.voice=item.voice;
                    channel.blend=channel.started=now;
                    channel.next=now+Math.max(channel.overlap+.20,
                        item.duration-channel.overlap);
                }
            }
            const blend=this.#clamp((now-channel.blend)/channel.overlap);
            try {
                channel.voice.setGain(
                    this.#clamp(channel.gain*Math.sin(blend*Math.PI/2)));
                if(channel.tail) {
                    channel.tail.setGain(
                        this.#clamp(channel.gain*Math.cos(blend*Math.PI/2)));
                    if(blend>=1) {
                        this.#stopVoice(channel.tail);
                        channel.tail=null;
                    }
                }
            }catch(_error) {
                this.#stop(channel);
            }
        }
        static #update(dt) {
            if(!this.#installed||!this.#enabled||this.#unavailable)return;
            if(!Number.isFinite(dt)||dt<=0||dt>1)return;
            this.#seconds+=dt;
            if(this.#seconds<this.#sampleAt)return;
            this.#sampleAt=this.#seconds+.06;
            const elapsed=Math.min(.25,Math.max(0,
                this.#seconds-this.#lastMixAt));
            this.#lastMixAt=this.#seconds;
            let s;
            try{s=Sky.state();}
            catch(_error){return;}
            const flash=this.#clamp(Number(s.lightningFlash)||0);
            const rain=this.#clamp(Number(s.rainIntensity)||0);
            const gust=this.#clamp(Number(s.windGustiness)||0);
            const convection=this.#clamp(Number(s.convectiveClouds)||0);
            const indoor=this.#clamp(Number(s.interiorInfluence)||0);
            const exposure=(1-indoor*.88)*(s.isUnderwater?.06:1);
            const storm=(rain>.35&&convection>.2)||gust>.67||flash>.35;
            // Conservative mix: ambience stays far below gameplay dialogue,
            // without the harsh high-frequency shelf of synthetic noise.
            const windLevel=exposure*this.#clamp(
                Math.max(0,gust-.08)*.095+(storm?.038:0));
            const rainLevel=exposure*.16*Math.pow(rain,.8);
            this.#ambience(this.#wind,windLevel,elapsed);
            this.#ambience(this.#rain,rainLevel,elapsed);
            const listener=this.#listenerPosition(s);
            const strikes=Array.isArray(s.lightningStrikes)?s.lightningStrikes:[s.lightningStrike];
            const present=new Set(strikes.filter(Boolean).map(v=>v.id));
            for(const id of this.#seenStrikes)
                if(!present.has(id))this.#seenStrikes.delete(id);
            if(this.#isPoint(listener))for(const strike of strikes) {
                if(!strike||strike.resolved!==true||!Number.isSafeInteger(strike.id)||
                   strike.id<=0||this.#seenStrikes.has(strike.id))continue;
                this.#seenStrikes.add(strike.id);
                this.#lastStrikeId=Math.max(this.#lastStrikeId,strike.id);
                this.#registerThunder(strike,listener,s);
            }
            this.#lastFlash=flash;
            for(let i=this.#pending.length-1;i>=0;--i) {
                const event=this.#pending[i];
                if(event.at>this.#seconds)continue;
                if(event.gain>.004)this.#play(event.clip,this.#clamp(event.gain),
                    event.asset,event.position);
                this.#pending.splice(i,1);
            }
            this.#listener=Object.freeze({
                wind:windLevel,rain:rainLevel,lightning:flash
            });
        }
    }
