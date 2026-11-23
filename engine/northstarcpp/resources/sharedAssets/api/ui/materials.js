    // Native GPU UI shader material parameter binding, factored out of UI.
    // It is not a second UI document or renderer implementation.
    class UIShaderMaterials {
        static bind(root,panelId,definitions) {
            if(!root || typeof root.onChange!=="function" ||
               typeof root.set!=="function" || !root.has(panelId))
                throw new TypeError("Shader materials need a valid UI root panel");
            if(!Array.isArray(definitions) || definitions.length>12)
                throw new RangeError("GPU UI materials accept at most 12 selectors");
            const effects=Object.freeze({none:0,glow:1,scan:2,phosphor:3});
            const defs=new Map(),bounds=new Map();
            const number=(v,name)=> {
                if(typeof v!=="number" || !Number.isFinite(v)||v<0||v>1)
                    throw new RangeError("Invalid UI material "+name);
                return v;
            };
            const parseColor=value=>{
                if(typeof value!=="string" || !/^#[0-9a-fA-F]{6}$/.test(value))
                    throw new TypeError("UI material tint requires #RRGGBB");
                return [1,3,5].map(i=>parseInt(value.slice(i,i+2),16)/255);
            };
            const normalize=(id,options)=>{
                if(typeof id!=="string" || !/^[A-Za-z][A-Za-z0-9_-]{0,39}$/.test(id))
                    throw new TypeError("Invalid UI material selector name");
                if(!options || typeof options!=="object" || Array.isArray(options))
                    throw new TypeError("Invalid UI material parameters");
                const effect=options.effect??"glow";
                if(!Object.hasOwn(effects,effect))
                    throw new TypeError("Unknown GPU UI material effect");
                return {
                    effect:effects[effect],
                    strength:number(options.strength??0.75,"strength"),
                    radius:number(options.radius??0.3,"radius"),
                    tint:parseColor(options.tint??"#72d9ff"),
                    opacity:number(options.opacity??1,"opacity")
                };
            };
            for(const def of definitions) {
                if(!def || defs.has(def.id))
                    throw new TypeError("GPU UI material selectors must be unique");
                defs.set(def.id,normalize(def.id,def));
            }
            let disposed=false,lastPayload="";
            const publish=()=>{
                if(disposed)return;
                const items=[];
                for(const [id,def] of defs){
                    const rect=bounds.get(id);
                    if(!rect)continue;
                    items.push({id,rect,effect:def.effect,
                        strength:def.strength,radius:def.radius,
                        tint:[...def.tint,def.opacity]});
                }
                const json=JSON.stringify({version:1,regions:items});
                if(json.length>2048)
                    throw new RangeError("GPU material property exceeds 2048 bytes");
                if(json===lastPayload)return;
                // Preserve the previous signature if native publication fails.
                root.set(panelId,{ui_shader_materials:json});
                lastPayload=json;
            };
            const listener=event=>{
                let message;
                try {message=JSON.parse(String(event?.value??""));} catch {return;}
                if(message?.ns_material_layout!==1 || !Array.isArray(message.regions))
                    return;
                const next=new Map();
                for(const record of message.regions.slice(0,12)){
                    if(!Array.isArray(record)||record.length!==5 ||
                       !defs.has(record[0]))continue;
                    const rect=record.slice(1);
                    if(!rect.every(v=>typeof v==="number"&&Number.isFinite(v)&&
                                   v>=0&&v<=1) ||
                       rect[2]<=0||rect[3]<=0 ||
                       rect[0]+rect[2]>1.002||rect[1]+rect[3]>1.002)continue;
                    next.set(record[0],rect);
                }
                bounds.clear();
                for(const [id,rect] of next)bounds.set(id,rect);
                publish();
            };
            root.onChange(panelId,listener);
            return Object.freeze({
                set(id,values){
                    if(disposed||!defs.has(id))
                        throw new RangeError("Shader material is not active: "+id);
                    const before=defs.get(id);
                    const effect=Object.keys(effects).find(k=>effects[k]===before.effect);
                    const next=normalize(id,{
                        effect,strength:before.strength,radius:before.radius,
                        tint:"#"+before.tint.map(x=>Math.round(x*255).toString(16).padStart(2,"0")).join(""),
                        opacity:before.opacity,
                        ...values
                    });
                    defs.set(id,next);
                    try { publish(); }
                    catch(error) {
                        defs.set(id,before);
                        throw error;
                    }
                    return this;
                },
                dispose(){
                    if(disposed)return;
                    disposed=true;
                    root.off(panelId,"change",listener);
                    bounds.clear();
                    root.set(panelId,{ui_shader_materials:JSON.stringify({version:1,regions:[]})});
                },
                get count(){return bounds.size;}
            });
        }
    }

