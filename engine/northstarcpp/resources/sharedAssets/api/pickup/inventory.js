    // Bounded stacks for general items. Equipment remains with WeaponInventory.
    class PickupInventory {
        #stacks = new Map();
        #slots;
        #stackLimit;

        constructor({slots = 16, stackLimit = 99} = {}) {
            this.#slots = PickupInventory.#integer(slots, "Inventory slots", 1024);
            this.#stackLimit = PickupInventory.#integer(stackLimit, "Stack limit", 1000000);
        }

        static #integer(value, label, max = 1000000) {
            if (!Number.isSafeInteger(value) || value < 1 || value > max)
                throw new RangeError(label + " must be an integer within 1.." + max);
            return value;
        }

        count(item) {
            return this.#stacks.get(Contracts.identifier(item, "Item ID")) ?? 0;
        }

        add(item, count = 1) {
            const previous = this.count(item);
            PickupInventory.#integer(count, "Item quantity");
            if ((!previous && this.#stacks.size >= this.#slots) ||
                count > this.#stackLimit - previous)
                return false;
            this.#stacks.set(item, previous + count);
            return true;
        }

        take(item, count = 1) {
            const previous = this.count(item);
            PickupInventory.#integer(count, "Item quantity");
            if (count > previous) return false;
            if (count === previous) this.#stacks.delete(item);
            else this.#stacks.set(item, previous - count);
            return true;
        }

        list() {
            return Object.freeze([...this.#stacks].map(([item, count]) =>
                Object.freeze({item, count})));
        }
    }
