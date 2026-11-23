    // Versioned weapon state replication over a user-supplied transport.
    // This is a transport-neutral contract, not a simulated network stack.
    class WeaponReplication {
        #inventory;
        #transport;
        #role;
        #channel;
        #subscriptions=[];
        #pending=null;
        #lastReceived=-1;
        #lastSent=-1;
        #disposed=false;

        constructor({inventory,transport,role="authority",
                     channel="weapon.state"}={}) {
            if(!(inventory instanceof WeaponInventory) ||
               !transport || typeof transport.publish!=="function" ||
               typeof transport.subscribe!=="function" ||
               !["authority","replica"].includes(role) ||
               typeof channel!=="string" ||
               !/^[a-zA-Z][a-zA-Z0-9_.:-]{0,95}$/.test(channel))
                throw new TypeError("Invalid weapon replication contract");
            this.#inventory=inventory;
            this.#transport=transport;
            this.#role=role;
            this.#channel=channel;
            if(role==="replica") {
                const release=transport.subscribe(channel,packet=>this.receive(packet));
                if(typeof release!=="function")
                    throw new TypeError("Transport subscribe must return disposer");
                this.#subscriptions.push(release);
            }else {
                const events=["added","removed","equipped","unequipped","ammo",
                    "ammoPool","fired","reload","reloaded","component","dropped"];
                for(const name of events)
                    this.#subscriptions.push(inventory.on(name,()=>this.publish()));
            }
        }
        get role() {return this.#role;}
        get pendingRevision() {return this.#pending?.revision??null;}
        get lastReceivedRevision() {return this.#lastReceived;}
        get disposed() {return this.#disposed;}
        publish() {
            if(this.#disposed || this.#role!=="authority")
                throw new Error("Only the authority may publish weapon state");
            const packet=this.#inventory.saveState();
            if(packet.revision<=this.#lastSent)return false;
            const data=JSON.stringify(packet);
            if(data.length>262144)
                throw new RangeError("Weapon packet exceeds size limit");
            this.#transport.publish(this.#channel,data);
            this.#lastSent=packet.revision;
            return true;
        }
        receive(payload) {
            if(this.#disposed || this.#role!=="replica")
                throw new Error("Only replicas can accept weapon packets");
            if(typeof payload!=="string" || payload.length>262144)
                throw new TypeError("Invalid weapon network packet");
            const packet=JSON.parse(payload);
            if(!packet || packet.schemaVersion!==2 ||
               packet.ownerId!==this.#inventory.ownerId ||
               !Number.isSafeInteger(packet.revision) ||
               packet.revision<0 ||
               packet.revision<=this.#lastReceived ||
               !Array.isArray(packet.items) ||
               !Array.isArray(packet.ammoPools))
                return false;
            this.#pending=packet;
            this.#lastReceived=packet.revision;
            // Application is explicit: live replica animation/physics must be
            // paused or reinitialized by the network/ECS owner at a safe tick.
            return true;
        }
        apply() {
            if(this.#disposed || this.#role!=="replica")
                throw new Error("Only replicas may apply weapon state");
            if(!this.#pending)return false;
            // WeaponInventory.loadState validates the ENTIRE packet before
            // mutating and rejects changes to an equipped actor.
            const selected=this.#inventory.loadState(this.#pending);
            this.#pending=null;
            return selected??true;
        }
        dispose() {
            if(this.#disposed)return false;
            this.#disposed=true;
            for(const release of this.#subscriptions.splice(0).reverse())
                release();
            this.#pending=null;
            return true;
        }
    }
