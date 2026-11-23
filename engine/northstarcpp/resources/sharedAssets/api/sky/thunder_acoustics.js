    // Physically timed world-space thunder; no synthesized noise or arbitrary
    // flash-to-thunder offsets. Coordinates are metres, time is seconds.
    class SkyThunderAcoustics {
        static #valid(position) {
            return position && typeof position==="object" &&
                [position.x,position.y,position.z].every(Number.isFinite);
        }
        static speedOfSound(temperatureCelsius=20) {
            if(!Number.isFinite(temperatureCelsius) ||
               temperatureCelsius < -60 || temperatureCelsius > 60)
                throw new RangeError("Air temperature must be -60..60 C");
            // Dry-air thermodynamic estimate; 343.2 m/s at 20 C.
            return 331.3*Math.sqrt((273.15+temperatureCelsius)/273.15);
        }
        static propagation(strike,listener,{temperatureCelsius=20,wind=null}={}) {
            if(!this.#valid(strike) || !this.#valid(listener))
                throw new RangeError("Thunder requires actual strike/listener XYZ");
            const dx=listener.x-strike.x,dy=listener.y-strike.y,
                  dz=listener.z-strike.z;
            const distanceMeters=Math.hypot(dx,dy,dz);
            if(!Number.isFinite(distanceMeters) || distanceMeters>100000)
                throw new RangeError("Thunder distance exceeds physical simulation bounds");
            let speed=this.speedOfSound(temperatureCelsius);
            if(wind!==null) {
                if(!this.#valid(wind))
                    throw new RangeError("Wind velocity must be XYZ metres/sec");
                if(distanceMeters>1e-9)
                    speed+=(wind.x*dx+wind.y*dy+wind.z*dz)/distanceMeters;
            }
            if(speed<200 || speed>500)
                throw new RangeError("Invalid effective propagation speed");
            return Object.freeze({
                distanceMeters,
                speedMetersPerSecond:speed,
                delaySeconds:distanceMeters/speed
            });
        }
    }
