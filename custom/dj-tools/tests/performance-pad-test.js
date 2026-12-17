const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

function makeMapping(performance) {
    const values = new Map();
    const key = (group, control) => `${group},${control}`;
    const deck = {
        vDeckNo: [0, 1, 2, 3, 4],
        shiftPressed: {left: false, right: false},
        shiftLeft() { this.shiftPressed.left = false; },
        shiftRight() { this.shiftPressed.right = false; },
        hotcueNActivate() {}, hotcueNClear() {}, jog() {}, play() {},
        toggleDeck(channel, control, value, status, group) {
            if (value) {
                const side = Number(group.match(/Channel(\d)/)[1]);
                this.vDeckNo[side] = side === 1 ? 4 - this.vDeckNo[side] : 6 - this.vDeckNo[side];
            }
        },
    };
    const context = {
        DDJ200: deck,
        script: {deckFromGroup(group) { return Number(group.match(/Channel(\d)/)[1]); }},
        engine: {
            setValue(group, control, value) { values.set(key(group, control), value); },
            getValue(group, control) { return values.get(key(group, control)) || 0; },
            makeConnection() {}, stopTimer() {}, beginTimer() { return 1; },
        },
        midi: {sendShortMsg() {}},
    };
    vm.createContext(context);
    const controllers = path.join(__dirname, '..', 'controllers');
    vm.runInContext(fs.readFileSync(path.join(controllers, 'DDJ-200-beatloop-pads.js'), 'utf8'), context);
    if (performance) {
        vm.runInContext(fs.readFileSync(path.join(controllers, 'DDJ-200-performance.js'), 'utf8'), context);
    }
    context.DDJ200Loops.refreshDeck = () => {};
    return {context, values, key};
}

const {context, values, key} = makeMapping(true);
context.DDJ200Loops.init();
for (let side = 1; side <= 2; ++side) {
    const group = `[Channel${side}]`;
    const effect = `[EffectRack1_EffectUnit${side}_Effect3]`;
    assert.equal(values.get(key(effect, 'load_reverse_beat')), 0);
    assert.equal(values.get(key(`[EffectRack1_EffectUnit${side}_Effect1]`, 'load_performance_tremolo')), 0);
    assert.equal(values.get(key(`[EffectRack1_EffectUnit${side}_Effect2]`, 'load_performance_delay')), 0);
    context.DDJ200Loops.tremolo(0, 3, 127, 0, group);
    assert.equal(values.get(key(effect, 'parameter1')), 1);
    context.DDJ200Loops.tremolo(0, 3, 0, 0, group);
    assert.equal(values.get(key(effect, 'parameter1')), 0);
    context.DDJ200Loops.tremolo(0, 3, 127, 0, group);
    context.DDJ200[side === 1 ? 'shiftLeft' : 'shiftRight']();
    assert.equal(values.get(key(effect, 'parameter1')), 0);
}
context.DDJ200Loops.tremolo(0, 3, 127, 0, '[Channel1]');
context.DDJ200.toggleDeck(0, 0, 127, 0, '[Channel1]');
assert.equal(values.get(key('[EffectRack1_EffectUnit1_Effect3]', 'parameter1')), 0);
assert.equal(values.get(key('[EffectRack1_EffectUnit1]', 'group_[Channel3]_enable')), 1);
assert.equal(values.get(key('[EffectRack1_EffectUnit1]', 'group_[Channel1]_enable')), 0);
context.DDJ200Loops.shutdown();
assert.equal(values.get(key('[EffectRack1_EffectUnit1_Effect3]', 'parameter1')), 0);

const discovery = makeMapping(false);
discovery.context.DDJ200Loops.tremolo(0, 3, 127, 0, '[Channel1]');
assert.equal(discovery.values.get(discovery.key('[EffectRack1_EffectUnit1_Effect1]', 'parameter2')), 1);
assert.equal(discovery.values.has(discovery.key('[EffectRack1_EffectUnit1_Effect3]', 'parameter1')), false);
console.log('Performance hold/release, shift release, shutdown, and Discovery mapping passed');
