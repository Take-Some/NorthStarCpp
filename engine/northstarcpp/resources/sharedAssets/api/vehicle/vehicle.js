    // Shared vehicle controls; project rig configuration remains in .nvehicle.
    class VehicleHandle {
        #index;
        constructor(index) {
            this.#index = Contracts.index(index, "Vehicle index");
        }
        get index() { return this.#index; }
        get state() { return Vehicle.state(this.#index); }
        get motion() { return Vehicle.motion(this.#index); }
        get powertrain() { return Vehicle.powertrainState(this.#index); }
        drive(controls) { return Vehicle.drive(this.#index, controls); }
        navigate(destination) { return Vehicle.navigate(this.#index, destination); }
        selectGear(gear) { return Vehicle.selectGear(this.#index, gear); }
        stop() { return Vehicle.drive(this.#index, {brake: 1}); }
        detach() { return Vehicle.detach(this.#index); }
    }
    class Vehicle {
        static #index(value) { return Contracts.index(value, "Vehicle index"); }
        static #number(value, name, min, max) {
            return Contracts.number(value,name,min,max);
        }
        static available() { return typeof engine.vehicle.drive?.controls === "function"; }
        /** Non-owning handle; never spawns a duplicate vehicle. */
        static handle(index) { return new VehicleHandle(Vehicle.#index(index)); }
        static attach(index, wheelbase, maxSpeed) {
            Vehicle.#index(index);
            Vehicle.#number(wheelbase, "wheelbase", 0.1, 100);
            Vehicle.#number(maxSpeed, "maxSpeed", 0.1, 1000);
            return engine.vehicle.core.attach(index, wheelbase, maxSpeed);
        }
        static configureRig(index, path) {
            Vehicle.#index(index);
            return engine.vehicle.drive.configureRig(index,
                Contracts.vfs(path, ".nvehicle"));
        }
        static controls(index, throttle, steer, brake) {
            Vehicle.#index(index);
            Vehicle.#number(throttle, "throttle", -1, 1);
            Vehicle.#number(steer, "steer", -1, 1);
            Vehicle.#number(brake, "brake", 0, 1);
            return engine.vehicle.drive.controls(index, throttle, steer, brake);
        }
        static drive(index, options = {}) {
            const {throttle = 0, steer = 0, brake = 0} =
                Contracts.options(options,"Vehicle controls");
            return Vehicle.controls(index, throttle, steer, brake);
        }
        static loadRoadGraph(path) {
            return engine.vehicle.navigation.loadRoadGraph(
                Contracts.vfs(path, ".nroads"));
        }
        static configureSignal(id, options = {}) {
            const {green = 18, yellow = 3, red = 16, offset = 0} =
                Contracts.options(options, "Traffic signal timing");
            Contracts.index(id,"Traffic signal ID");
            Vehicle.#number(green,"signal.green",1,300);
            Vehicle.#number(yellow,"signal.yellow",1,30);
            Vehicle.#number(red,"signal.red",1,300);
            Vehicle.#number(offset,"signal.offset",-100000,100000);
            return engine.vehicle.navigation.configureSignal(
                id, green, yellow, red, offset);
        }
        static setSignal(id, color) {
            Contracts.index(id,"Traffic signal ID");
            if(!["red","yellow","green","auto"].includes(color))
                throw new RangeError("Signal color: red/yellow/green/auto");
            return engine.vehicle.navigation.setSignal(id,color);
        }
        static signalState(id) {
            return engine.vehicle.navigation.signalState(
                Contracts.index(id,"Traffic signal ID"));
        }
        /** Resolve an instanced shared traffic-light prefab to its unique
         *  junction id. Works for the prefab root or one of its children.
         *  Place prefab, then Vehicle.setSignal(Vehicle.signalIdForEntity(root.index),"green").
         */
        static signalIdForEntity(index) {
            return engine.vehicle.navigation.signalIdForEntity(
                Vehicle.#index(index));
        }
        static routeTo(index, options = {}) {
            Vehicle.#index(index);
            const {x, z, speed, radius = 2} =
                Contracts.options(options,"Vehicle road destination");
            Vehicle.#number(x, "route.x", -1e6, 1e6);
            Vehicle.#number(z, "route.z", -1e6, 1e6);
            Vehicle.#number(speed, "route.speed", 0.1, 90);
            Vehicle.#number(radius, "route.radius", .5, 100);
            return engine.vehicle.navigation.routeTo(index,x,z,speed,radius);
        }
        static waypoint(index, x, z, speed, radius = 2) {
            Vehicle.#index(index);
            Vehicle.#number(x, "waypoint.x", -1e6, 1e6);
            Vehicle.#number(z, "waypoint.z", -1e6, 1e6);
            Vehicle.#number(speed, "waypoint.speed", 0, 1000);
            Vehicle.#number(radius, "waypoint.radius", 0.1, 1000);
            return engine.vehicle.navigation.waypoint(index, x, z, speed, radius);
        }
        static navigate(index, options = {}) {
            const {x, z, speed, radius = 2} =
                Contracts.options(options,"Vehicle destination");
            return Vehicle.waypoint(index, x, z, speed, radius);
        }
        static state(index) { return engine.vehicle.core.state(Vehicle.#index(index)); }
        static motion(index) { return engine.vehicle.core.motion(Vehicle.#index(index)); }
        static powertrainState(index) { return engine.vehicle.drive.powertrainState(Vehicle.#index(index)); }
        static selectGear(index, gear) {
            Vehicle.#index(index);
            if (!Number.isSafeInteger(gear) || gear < -1 || gear > 8)
                throw new RangeError("Gear must be -1, 0 or 1..8");
            return engine.vehicle.drive.selectGear(index, gear);
        }
        static wheelState(index, wheel) { return engine.vehicle.wheels.wheelState(Vehicle.#index(index), wheel); }
        static wheelPose(index, wheel) { return engine.vehicle.wheels.wheelPose(Vehicle.#index(index), wheel); }
        static wheelCount(index) { return engine.vehicle.wheels.wheelCount(Vehicle.#index(index)); }
        static seatCount(index) { return engine.vehicle.seats.seatCount(Vehicle.#index(index)); }
        static seatMotion(index, seat) { return engine.vehicle.seats.seatMotion(Vehicle.#index(index), seat); }
        static seatState(index, seat) { return engine.vehicle.seats.seatState(Vehicle.#index(index), seat); }
        static occupy(index, seat, entity) { return engine.vehicle.seats.occupy(Vehicle.#index(index), seat, entity); }
        /** The authored driver role (1) is the only seat that can accept local driving input. */
        static driverSeat(index) {
            for (let seat=0,n=Vehicle.seatCount(index);seat<n;seat++)
                if (Vehicle.seatState(index,seat).role===1)return seat;
            throw new Error("Vehicle has no driver seat");
        }
        static enterDriver(index, pawnId=Player.entityId) {
            if(!pawnId)throw new Error("A possessed Pawn is required to drive");
            const seat=Vehicle.driverSeat(index);
            if(String(Vehicle.seatState(index,seat).occupant)!=="0")
                throw new Error("Driver seat is occupied");
            Vehicle.drive(index,{throttle:0,steer:0,brake:1});
            Vehicle.occupy(index,seat,pawnId);
            return seat;
        }
        /** Collision-safe Jolt exit: try the left door, then the right. */
        static exitDriver(index,pawnId=Player.entityId) {
            const seat=Vehicle.driverSeat(index);
            if(String(Vehicle.seatState(index,seat).occupant)!==String(pawnId))
                throw new Error("Pawn is not driving this vehicle");
            Vehicle.drive(index,{throttle:0,steer:0,brake:1});
            const state=Vehicle.state(index);
            if(Math.abs(state.speed)>0.8)
                throw new Error("Stop the vehicle before exiting");
            const heading=state.heading;
            let blocked;
            for(const side of [-1,1]) {
                const exit={
                    x:state.x+side*Math.cos(heading)*2.7,
                    y:state.y+0.45,
                    z:state.z-side*Math.sin(heading)*2.7
                };
                try{return Vehicle.exitSeat(index,seat,pawnId,exit);}
                catch(error){blocked=error;}
            }
            throw blocked??new Error("No safe vehicle exit");
        }
        static release(index, seat, entity) { return engine.vehicle.seats.release(Vehicle.#index(index), seat, entity); }
        static damageState(index) {
            return engine.vehicle.damage.state(Vehicle.#index(index));
        }
        static applyImpact(index, energyJoules) {
            Vehicle.#index(index);
            Vehicle.#number(energyJoules, "impact energy J", 0, 1e11);
            return engine.vehicle.damage.applyImpact(index, energyJoules);
        }
        static repair(index) {
            return engine.vehicle.damage.repair(Vehicle.#index(index));
        }
        // Exit is explicit: body only re-enters Jolt after a collision-free
        // world-space egress test; no in-cabin physics pop.
        static exitSeat(index, seat, entity, {x, y, z}) {
            Vehicle.#index(index);
            Vehicle.#number(x, "exit.x", -1e7, 1e7);
            Vehicle.#number(y, "exit.y", -1e7, 1e7);
            Vehicle.#number(z, "exit.z", -1e7, 1e7);
            return engine.vehicle.seats.exitSeat(index, seat, entity, x, y, z);
        }
        static setDoor(index, door, open) { return engine.vehicle.doors.setDoor(Vehicle.#index(index), door, open); }
        static doorCount(index) { return engine.vehicle.doors.doorCount(Vehicle.#index(index)); }
        static doorState(index, door) { return engine.vehicle.doors.doorState(Vehicle.#index(index), door); }
        static detach(index) { return engine.vehicle.core.detach(Vehicle.#index(index)); }
        static provider() { return engine.vehicle.provider.provider(); }
        static count() { return engine.vehicle.core.count(); }
    }
