    // Repository metadata is cooked from native source sections; no authored look combinations.
    class CharacterWardrobe {
        #seed; #rig; #items; #bases; #bundles; #upper; #last="";
        constructor({seed=1,rig="female_base",includeCandidates=false}={}) {
            if(!Number.isSafeInteger(seed)||seed<0||seed>0xffffffff||typeof includeCandidates!=="boolean")
                throw new TypeError("Invalid wardrobe options");
            this.#seed=seed>>>0;this.#rig=rig;
            this.#items=WardrobeCatalog.items.filter(x=>x.rig===rig&&(includeCandidates||!x.candidate));
            this.#bases=WardrobeCatalog.bases.filter(x=>x.rig===rig&&(includeCandidates||!x.candidate));
            this.#upper=WardrobeCatalog.upperBundles.filter(x=>x.rig===rig&&(includeCandidates||!x.candidate)&&(!x.candidate||x.collision?.status==="no_strict_crossing_detected"));
            this.#bundles=new Map(WardrobeCatalog.bundles.filter(x=>x.rig===rig).map(x=>[x.components.join("|"),x]));
            if(!this.#bases.length)throw new RangeError("No compatible wardrobe base for "+rig);
            for(const slot of ["Head","UpperBody","LowerBody","Footwear"])
                if(!this.#items.some(x=>x.category===slot))throw new RangeError("Empty wardrobe slot "+slot);
        }
        #random(){
            // Independent random stream from population/locomotion selection.
            this.#seed=(this.#seed+0x6D2B79F5)>>>0;
            let t=this.#seed;t=Math.imul(t^(t>>>15),t|1);
            t^=t+Math.imul(t^(t>>>7),t|61);
            return ((t^(t>>>14))>>>0)/4294967296;
        }
        #pick(items){return items[Math.floor(this.#random()*items.length)];}
        #choose(category){return this.#pick(this.#items.filter(x=>x.category===category));}
        #optional(category,probability,predicate=()=>true){
            const pool=this.#items.filter(x=>x.category===category&&predicate(x));
            return pool.length&&this.#random()<probability?this.#pick(pool):null;
        }
        list(category){
            return Object.freeze(this.#items.filter(x=>category===undefined||x.category===category)
                .map(x=>Object.freeze({id:x.id,category:x.category,model:x.model,rig:x.rig,candidate:x.candidate})));
        }
        generate(){
            let look;
            for(let attempt=0;attempt<8;attempt++){
                const base=this.#pick(this.#bases);
                const selected={};
                for(const slot of ["Head","UpperBody","LowerBody","Footwear"])
                    selected[slot]=this.#choose(slot);
                selected.Hair=base.allowBald?this.#optional("Hair",.85):this.#choose("Hair");
                const upper=this.#upper.find(x=>x.model===selected.UpperBody.model);
                let layers=upper??null;
                if(upper){
                    // Choose a compatible outer independently of the inner.
                    // Original pair is the default; cross-source combinations require opt-in.
                    layers=this.#pick(this.#upper.filter(x=>x.inner===upper.inner));
                }
                selected.Headwear=this.#optional("Headwear",.32,x=>!x.requiresHairFit||x.requiresHairFit===selected.Hair?.hairFit);
                selected.Eyewear=this.#optional("Eyewear",.28);
                selected.Neckwear=this.#optional("Neckwear",.36);
                const accessories=["Headwear","Eyewear","Neckwear"].map(k=>selected[k]?.id).filter(Boolean).sort();
                const slots={};
                for(const slot of ["Head","Hair","UpperBody","LowerBody","Footwear"])if(selected[slot])slots[slot]=selected[slot].model;
                if(layers)slots.UpperBody=layers.model;
                if(accessories.length){
                    const bundle=this.#bundles.get(accessories.join("|"));
                    if(!bundle)throw new Error("Missing cooked accessory combination");
                    slots.Accessories=bundle.model;
                }
                const items=Object.fromEntries(Object.entries(selected).map(([k,v])=>[k,v?.id??null]));
                const layerIds=Object.freeze({inner:layers?.inner??null,outer:layers?.outer??null});
                const id=Object.values(items).map(x=>x??"-").join("|")+(layers?"|"+(layers.outer??"-"):"");
                look=Object.freeze({id,rig:this.#rig,prefab:base.prefab,model:base.model,
                    items:Object.freeze(items),slots:Object.freeze(slots),layers:layerIds,coverage:layers?.coverage?Object.freeze({...layers.coverage,visibleSkin:Object.freeze([...layers.coverage.visibleSkin])}):null,
                    graph:base.graph,actions:base.actions?Object.freeze([...base.actions]):undefined,
                    candidate:!!(base.candidate||layers?.candidate||Object.values(selected).some(x=>x?.candidate===true)),visualVerified:false});
                if(id!==this.#last)break;
            }
            this.#last=look.id;return look;
        }
    }
