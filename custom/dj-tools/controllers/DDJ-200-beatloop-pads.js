// Pads 1–2 set beat-quantized manual loops; pads 3–4 toggle short beat rolls.
var DDJ200Loops = {};
DDJ200Loops.beats = ["0.5", "1", "0.5", "0.25"];
DDJ200Loops.manualSlip = {};
DDJ200Loops.endManualSlip = function(group) {
    var state = DDJ200Loops.manualSlip[group];
    if (!state) return;
    delete DDJ200Loops.manualSlip[group];
    // Mixxx catches up only when slip is disabled. If it was on beforehand,
    // leave it off long enough for the audio engine to process the transition.
    engine.setValue(group, "slip_enabled", 0);
    if (state.wasEnabled) {
        engine.beginTimer(80, function() {
            if (!DDJ200Loops.manualSlip[group]) engine.setValue(group, "slip_enabled", 1);
        }, true);
    }
};

DDJ200Loops.activate = function(channel, control, value, status, group) {
    if (!value || control >= DDJ200Loops.beats.length) return;
    var side = script.deckFromGroup(group);
    var deckGroup = "[Channel" + DDJ200.vDeckNo[side] + "]";
    if (control < 2) {
        DDJ200Loops.manualLoop(deckGroup, control);
        return;
    }
    if (DDJ200Loops.manualSlip[deckGroup]) {
        engine.setValue(deckGroup, "loop_enabled", 0);
        DDJ200Loops.endManualSlip(deckGroup);
    }
    var selected = "beatlooproll_" + DDJ200Loops.beats[control] + "_activate";
    var wasActive = engine.getValue(deckGroup, selected) !== 0;
    // End any previous latched roll before selecting another length.
    for (var pad = 0; pad < DDJ200Loops.beats.length; pad++) {
        var key = "beatlooproll_" + DDJ200Loops.beats[pad] + "_activate";
        if (engine.getValue(deckGroup, key)) engine.setValue(deckGroup, key, 0);
    }
    if (!wasActive) {
        engine.setValue(deckGroup, "quantize", 1);
        engine.setValue(deckGroup, selected, 1);
    }
};


// Snap manual loop points to the nearest whole beat.
DDJ200Loops.manualLoop = function(group, pad) {
    if (pad === 1 && engine.getValue(group, "loop_enabled")) {
        engine.setValue(group, "loop_enabled", 0);
        DDJ200Loops.endManualSlip(group);
        return;
    }
    var samples = engine.getValue(group, "track_samples");
    var position = engine.getValue(group, "playposition") * samples;
    var previous = engine.getValue(group, "beat_prev");
    var next = engine.getValue(group, "beat_next");
    if (samples <= 0 || previous < 0 || next <= previous || !isFinite(position)) return;
    var beatLength = next - previous;
    var snapped = previous + Math.round((position - previous) / beatLength) * beatLength;
    snapped = Math.max(0, Math.min(samples, Math.round(snapped / 2) * 2));
    if (pad === 0) {
        engine.setValue(group, "loop_enabled", 0);
        DDJ200Loops.endManualSlip(group);
        engine.setValue(group, "loop_end_position", -1);
        engine.setValue(group, "loop_start_position", snapped);
    } else {
        var start = engine.getValue(group, "loop_start_position");
        if (start < 0 || snapped <= start) return;
        engine.setValue(group, "loop_end_position", snapped);
        DDJ200Loops.manualSlip[group] = {wasEnabled: engine.getValue(group, "slip_enabled") !== 0};
        engine.setValue(group, "slip_enabled", 1);
        engine.setValue(group, "loop_enabled", 1);
    }
};

DDJ200Loops.refreshDeck = function(group) {
    var virtualDeck = script.deckFromGroup(group);
    var physicalDeck = virtualDeck % 2 ? 1 : 2;
    if (DDJ200.vDeckNo[physicalDeck] !== virtualDeck) return;
    var normalStatus = 0x97 + 2 * (physicalDeck - 1);
    var shiftedStatus = normalStatus + 1;
    var effect = DDJ200Loops.effect(physicalDeck);
    var unit = DDJ200Loops.unit(physicalDeck);
    for (var pad = 0; pad < DDJ200Loops.beats.length; pad++) {
        var roll = pad === 0 ? engine.getValue(group, "loop_start_position") >= 0 :
            pad === 1 ? engine.getValue(group, "loop_enabled") :
            engine.getValue(group, "beatlooproll_" + DDJ200Loops.beats[pad] + "_activate");
        var tremolo = pad === 3 && DDJ200Loops.performanceMode ?
            engine.getValue(DDJ200Loops.reverse(physicalDeck), "parameter1") > 0 &&
            engine.getValue(unit, "group_" + group + "_enable") :
            pad === 0 ? engine.getValue(DDJ200Loops.delay(physicalDeck), "parameter4") > 0 &&
            engine.getValue(unit, "group_" + group + "_enable") :
            engine.getValue(effect, "enabled") &&
            engine.getValue(unit, "group_" + group + "_enable") &&
            Math.abs(engine.getValue(effect, "parameter2") - DDJ200Loops.rates[pad]) < 0.001;
        // The DDJ-200 has separate MIDI output channels for each Shift layer.
        midi.sendShortMsg(normalStatus, pad, roll ? 0x7f : 0);
        midi.sendShortMsg(shiftedStatus, pad, tremolo ? 0x7f : 0);
    }
    for (var cuePad = 4; cuePad < 8; cuePad++) {
        var lit = engine.getValue(group, "hotcue_" + (cuePad - 3) + "_enabled");
        midi.sendShortMsg(normalStatus, cuePad, lit ? 0x7f : 0);
        midi.sendShortMsg(shiftedStatus, cuePad, lit ? 0x7f : 0);
    }
};

// Refresh all pad LEDs when the original mapping reports hotcue changes.
DDJ200.switchPadLED = function(deck, pad, enabled) {
    DDJ200Loops.refreshDeck("[Channel" + DDJ200.vDeckNo[deck + 1] + "]");
};

DDJ200Loops.init = function() {
    for (var deck = 1; deck <= 4; deck++) {
        var group = "[Channel" + deck + "]";
        engine.makeConnection(group, "play", function(playing, changedGroup) {
            if (!playing) DDJ200Loops.braking[script.deckFromGroup(changedGroup)] = false;
        });
        engine.makeConnection(group, "bpm", function(bpm, changedGroup) {
            var deck = script.deckFromGroup(changedGroup);
            var side = deck % 2 ? 1 : 2;
            if (DDJ200.vDeckNo[side] === deck && bpm >= 20 && bpm <= 300) {
                engine.setValue(DDJ200Loops.delay(side), "parameter9", bpm);
            }
        });
        ["loop_start_position", "loop_end_position", "loop_enabled"].forEach(function(key) {
            engine.makeConnection(group, key, function(value, changedGroup) {
                if (key === "loop_enabled" && !value && !engine.getValue(changedGroup, "loop_enabled")) {
                    DDJ200Loops.endManualSlip(changedGroup);
                }
                DDJ200Loops.refreshDeck(changedGroup);
            });
        });
        for (var pad = 0; pad < DDJ200Loops.beats.length; pad++) {
            engine.makeConnection(group, "beatlooproll_" + DDJ200Loops.beats[pad] + "_activate",
                function(value, changedGroup) { DDJ200Loops.refreshDeck(changedGroup); });
        }
    }
    for (var side = 1; side <= 2; side++) {
        var unit = DDJ200Loops.unit(side);
        var effect = DDJ200Loops.effect(side);
        if (DDJ200Loops.performanceMode) {
            engine.setValue(effect, "load_performance_tremolo", 1);
            engine.setValue(effect, "load_performance_tremolo", 0);
        } else {
            engine.setValue(effect, "loaded_effect", 2);
        }
        engine.setValue(effect, "enabled", 0);
        engine.setValue(unit, "mix", 1);
        engine.setValue(effect, "meta", 1); // keep the linked depth at 100%
        engine.setValue(effect, "parameter1", 1); // full tremolo depth
        engine.setValue(effect, "parameter3", 0.5); // even on/off width
        engine.setValue(effect, "parameter4", 0.02); // near-square waveform
        if (DDJ200Loops.performanceMode) {
            engine.setValue(unit, "enabled", 1);
            engine.setValue(unit, "mix_mode", 0);
            var reverse = DDJ200Loops.reverse(side);
            engine.setValue(reverse, "load_reverse_beat", 1);
            engine.setValue(reverse, "load_reverse_beat", 0);
            engine.makeConnection(reverse, "parameter1", function(value, changedGroup) {
                var changedSide = Number(changedGroup.match(/EffectUnit(\d)/)[1]);
                DDJ200Loops.refreshDeck("[Channel" + DDJ200.vDeckNo[changedSide] + "]");
            });
        }
        var delay = DDJ200Loops.delay(side);
        if (DDJ200Loops.performanceMode) {
            engine.setValue(delay, "load_performance_delay", 1);
            engine.setValue(delay, "load_performance_delay", 0);
        } else {
            engine.setValue(delay, "loaded_effect", 25);
        }
        engine.setValue(delay, "parameter9", 120); // replaced by the selected deck BPM
        engine.setValue(delay, "parameter1", 0); // send starts closed
        engine.setValue(delay, "parameter2", 1); // 100% feedback power
        engine.setValue(delay, "parameter3", 500); // feedback high-pass frequency, Hz
        engine.setValue(delay, "parameter4", 0); // dry until the pad is held
        engine.setValue(delay, "parameter5", 3000); // feedback low-pass frequency, Hz
        engine.setValue(delay, "parameter6", 0.05); // gentle feedback saturation
        engine.setValue(delay, "parameter7", 3); // jitter rate, Hz
        engine.setValue(delay, "parameter8", 0.15); // jitter amount, percent
        var sampleRate = engine.getValue("[Master]", "samplerate");
        if (sampleRate >= 8000 && sampleRate <= 192000) engine.setValue(delay, "parameter10", sampleRate);
        engine.setValue(delay, "enabled", 1); // keep processing the tail
        engine.makeConnection(delay, "parameter4", function(value, changedGroup) {
            var changedSide = Number(changedGroup.match(/EffectUnit(\d)/)[1]);
            DDJ200Loops.refreshDeck("[Channel" + DDJ200.vDeckNo[changedSide] + "]");
        });
        for (var target = 1; target <= 4; target++) {
            engine.setValue(unit, "group_[Channel" + target + "]_enable", target === side ? 1 : 0);
        }
        engine.makeConnection(effect, "enabled", function(value, group) {
            var side = Number(group.match(/EffectUnit(\d)/)[1]);
            DDJ200Loops.refreshDeck("[Channel" + DDJ200.vDeckNo[side] + "]");
        });
        engine.makeConnection(effect, "parameter2", function(value, group) {
            var side = Number(group.match(/EffectUnit(\d)/)[1]);
            DDJ200Loops.refreshDeck("[Channel" + DDJ200.vDeckNo[side] + "]");
        });
    }
    engine.makeConnection("[Master]", "samplerate", function(sampleRate) {
        if (sampleRate >= 8000 && sampleRate <= 192000) {
            for (var side = 1; side <= 2; side++) {
                engine.setValue(DDJ200Loops.delay(side), "parameter10", sampleRate);
            }
        }
    });
    DDJ200Loops.refreshDeck("[Channel1]");
    DDJ200Loops.refreshDeck("[Channel2]");
};

// Effect units 1 and 2 are dedicated to the left and right controller decks.
DDJ200Loops.rates = [8, 4, 2, 1];
DDJ200Loops.effect = function(side) {
    return "[EffectRack1_EffectUnit" + side + "_Effect1]";
};
DDJ200Loops.delay = function(side) {
    return "[EffectRack1_EffectUnit" + side + "_Effect2]";
};
DDJ200Loops.reverse = function(side) {
    return "[EffectRack1_EffectUnit" + side + "_Effect3]";
};
DDJ200Loops.shutdown = function() {
    if (DDJ200Loops.performanceMode) {
        for (var side = 1; side <= 2; side++) {
            engine.setValue(DDJ200Loops.reverse(side), "parameter1", 0);
        }
    }
};
DDJ200Loops.unit = function(side) {
    return "[EffectRack1_EffectUnit" + side + "]";
};
DDJ200Loops.sendTimers = {};
DDJ200Loops.tremolo = function(channel, control, value, status, group) {
    if (control >= 4) return;
    var side = script.deckFromGroup(group);
    var deck = DDJ200.vDeckNo[side];
    var unit = DDJ200Loops.unit(side);
    var effect = DDJ200Loops.effect(side);
    if (control === 3 && DDJ200Loops.performanceMode) {
        if (value) {
            for (var i = 1; i <= 4; i++) {
                engine.setValue(unit, "group_[Channel" + i + "]_enable", i === deck ? 1 : 0);
            }
            engine.setValue(unit, "mix_mode", 0);
            engine.setValue(unit, "mix", 1);
            engine.setValue(unit, "enabled", 1);
        }
        engine.setValue(DDJ200Loops.reverse(side), "parameter1", value ? 1 : 0);
        DDJ200Loops.refreshDeck("[Channel" + deck + "]");
        return;
    }
    if (control === 0) {
        if (value) {
            for (var i = 1; i <= 4; i++) {
                engine.setValue(unit, "group_[Channel" + i + "]_enable", i === deck ? 1 : 0);
            }
        }
        if (DDJ200Loops.sendTimers[side]) {
            engine.stopTimer(DDJ200Loops.sendTimers[side]);
            delete DDJ200Loops.sendTimers[side];
        }
        if (value) {
            // Do not let the effect unit add an extra dry signal around the plugin.
            engine.setValue(unit, "mix_mode", 0); // Dry/Wet
            engine.setValue(unit, "mix", 1);
            engine.setValue(unit, "enabled", 1);
            engine.setValue(DDJ200Loops.delay(side), "enabled", 1);
            var bpm = engine.getValue("[Channel" + deck + "]", "bpm");
            if (bpm < 20 || bpm > 300) bpm = 120;
            engine.setValue(DDJ200Loops.delay(side), "parameter9", bpm);
            var sampleRate = engine.getValue("[Master]", "samplerate");
            if (sampleRate >= 8000 && sampleRate <= 192000) engine.setValue(DDJ200Loops.delay(side), "parameter10", sampleRate);
            engine.setValue(DDJ200Loops.delay(side), "parameter4", 1);
            engine.setValue(DDJ200Loops.delay(side), "parameter1", 1);
            DDJ200Loops.sendTimers[side] = engine.beginTimer(Math.max(1, Math.ceil(45000 / bpm)), function() {
                engine.setValue(DDJ200Loops.delay(side), "parameter1", 0);
                delete DDJ200Loops.sendTimers[side];
            }, true);
        } else {
            engine.setValue(DDJ200Loops.delay(side), "parameter1", 0);
            engine.setValue(DDJ200Loops.delay(side), "parameter4", 0);
        }
        DDJ200Loops.refreshDeck("[Channel" + deck + "]");
        return;
    }
    if (!value) return;
    var route = "group_[Channel" + deck + "]_enable";
    var rate = DDJ200Loops.rates[control];
    var active = engine.getValue(effect, "enabled") &&
        engine.getValue(unit, route) &&
        Math.abs(engine.getValue(effect, "parameter2") - rate) < 0.001;
    if (active) {
        engine.setValue(effect, "enabled", 0);
    } else {
        for (var i = 1; i <= 4; i++) {
            engine.setValue(unit, "group_[Channel" + i + "]_enable", i === deck ? 1 : 0);
        }
        engine.setValue(effect, "parameter2", rate);
        engine.setValue(effect, "parameter3", 0.5);
        engine.setValue(effect, "parameter4", 0.02);
        engine.setValue(effect, "enabled", 1);
    }
    DDJ200Loops.refreshDeck("[Channel" + deck + "]");
};

// Refresh the LEDs when entering or leaving the shifted layer.
["Left", "Right"].forEach(function(name, index) {
    var original = DDJ200["shift" + name];
    DDJ200["shift" + name] = function() {
        original.apply(DDJ200, arguments);
        if (!DDJ200.shiftPressed[name.toLowerCase()]) {
            if (DDJ200Loops.performanceMode) {
                engine.setValue(DDJ200Loops.reverse(index + 1), "parameter1", 0);
            }
            if (DDJ200Loops.sendTimers[index + 1]) {
                engine.stopTimer(DDJ200Loops.sendTimers[index + 1]);
                delete DDJ200Loops.sendTimers[index + 1];
            }
            engine.setValue(DDJ200Loops.delay(index + 1), "parameter4", 0);
            engine.setValue(DDJ200Loops.delay(index + 1), "parameter1", 0);
        }
        DDJ200Loops.refreshDeck("[Channel" + DDJ200.vDeckNo[index + 1] + "]");
    };
});

// Pads 5–8 set or activate hotcues 1–4; Shift clears the same cues.
DDJ200Loops.originalHotcueActivate = DDJ200.hotcueNActivate;
DDJ200Loops.originalHotcueClear = DDJ200.hotcueNClear;
DDJ200.hotcueNActivate = function(channel, control, value, status, group) {
    if (control < 4 || control > 7) {
        return DDJ200Loops.originalHotcueActivate.apply(DDJ200, arguments);
    }
    if (!value) return;
    var deck = DDJ200.vDeckNo[script.deckFromGroup(group)];
    var deckGroup = "[Channel" + deck + "]";
    engine.setValue(deckGroup, "quantize", 1);
    engine.setValue(deckGroup, "hotcue_" + (control - 3) + "_activate", 1);
    DDJ200Loops.refreshDeck(deckGroup);
};
DDJ200.hotcueNClear = function(channel, control, value, status, group) {
    if (control < 4 || control > 7) {
        return DDJ200Loops.originalHotcueClear.apply(DDJ200, arguments);
    }
    if (!value) return;
    var deck = DDJ200.vDeckNo[script.deckFromGroup(group)];
    var deckGroup = "[Channel" + deck + "]";
    engine.setValue(deckGroup, "hotcue_" + (control - 3) + "_clear", 1);
    DDJ200Loops.refreshDeck(deckGroup);
};

// Jog moves the grid, and also playback when sync is enabled; Shift adjusts BPM.
DDJ200Loops.gridRemainder = {};
DDJ200Loops.gridJumpFlip = {};
DDJ200Loops.bpmDetent = {};
DDJ200Loops.bpmDetentWidth = 0.20;
DDJ200Loops.adjustBpm = function(deck, bpm, movement) {
    var state = DDJ200Loops.bpmDetent[deck];
    var direction = movement > 0 ? 1 : -1;
    var epsilon = 1e-7;
    if (state && Math.abs(bpm - state.bpm) > 0.001) {
        delete DDJ200Loops.bpmDetent[deck];
        state = null;
    }
    if (state) {
        if (direction !== state.direction) {
            delete DDJ200Loops.bpmDetent[deck];
        } else {
            var remaining = DDJ200Loops.bpmDetentWidth - state.extra;
            if (Math.abs(movement) <= remaining + epsilon) {
                state.extra += Math.abs(movement);
                return state.bpm;
            }
            movement -= direction * remaining;
            delete DDJ200Loops.bpmDetent[deck];
        }
    }
    // Starting exactly at a whole BPM should move away rather than re-enter it.
    var boundary = direction > 0 ? Math.floor(bpm + epsilon) + 1 : Math.ceil(bpm - epsilon) - 1;
    var target = bpm + movement;
    if ((direction > 0 && target >= boundary) || (direction < 0 && target <= boundary)) {
        var extra = Math.abs(target - boundary);
        if (extra <= DDJ200Loops.bpmDetentWidth + epsilon) {
            DDJ200Loops.bpmDetent[deck] = {bpm: boundary, direction: direction, extra: extra};
            return Math.max(1, boundary);
        }
        target -= direction * DDJ200Loops.bpmDetentWidth;
    }
    return Math.max(1, target);
};
DDJ200.jog = function(channel, control, value, status, group) {
    var side = script.deckFromGroup(group);
    var delta = value - 64;
    if (!delta) return;
    var deck = DDJ200.vDeckNo[side];
    if (!DDJ200.vDeck[deck].jogEnabled) return;
    var deckGroup = "[Channel" + deck + "]";
    if (DDJ200.shiftPressed[side === 1 ? "left" : "right"]) {
        var currentBpm = engine.getValue(deckGroup, "bpm");
        if (currentBpm > 0) {
            engine.setValue(deckGroup, "bpm", DDJ200Loops.adjustBpm(deck, currentBpm, delta * 0.01));
        }
        return;
    }
    var accumulated = (DDJ200Loops.gridRemainder[deck] || 0) + delta;
    var steps = accumulated < 0 ? Math.ceil(accumulated / 10) : Math.floor(accumulated / 10);
    DDJ200Loops.gridRemainder[deck] = accumulated - steps * 10;
    if (!steps) return;
    var syncEnabled = engine.getValue(deckGroup, "sync_enabled") !== 0;
    var bpm = engine.getValue(deckGroup, "bpm");
    var rate = engine.getValue(deckGroup, "rate_ratio");
    if (syncEnabled && (bpm <= 0 || rate <= 0)) return;
    var action = steps > 0 ? "beats_translate_later" : "beats_translate_earlier";
    for (var step = 0; step < Math.abs(steps); step++) {
        engine.setValue(deckGroup, action, 1);
        engine.setValue(deckGroup, action, 0);
    }
    if (syncEnabled) {
        // Translate the audio by the same 5 ms per step as the grid.
        var jump = steps * 0.005 * bpm / rate / 60;
        // Alternate an inaudible offset so repeated values trigger fresh seeks.
        DDJ200Loops.gridJumpFlip[deck] = !DDJ200Loops.gridJumpFlip[deck];
        engine.setValue(deckGroup, "beatjump", jump + (DDJ200Loops.gridJumpFlip[deck] ? 1e-9 : -1e-9));
    }
};

// Shift + Beat Sync cycles the selected virtual deck's pitch-fader range.
DDJ200Loops.tempoRange = function(channel, control, value, status, group) {
    if (!value) return;
    var deck = DDJ200.vDeckNo[script.deckFromGroup(group)];
    var deckGroup = "[Channel" + deck + "]";
    var current = engine.getValue(deckGroup, "rateRange");
    var ranges = [0.06, 0.08, 0.10, 0.16, 1.0];
    var next = ranges[0];
    for (var i = 0; i < ranges.length; i++) {
        if (ranges[i] > current + 0.001) { next = ranges[i]; break; }
    }
    engine.setValue(deckGroup, "rateRange", next);
    engine.softTakeover(deckGroup, "rate", true);
    engine.softTakeoverIgnoreNextValue(deckGroup, "rate");
};

// A running deck brakes to a stop; pressing Play during braking resumes it.
DDJ200Loops.braking = {};
DDJ200Loops.originalPlay = DDJ200.play;
DDJ200.play = function(channel, control, value, status, group) {
    if (!value) return;
    var deck = DDJ200.vDeckNo[script.deckFromGroup(group)];
    var deckGroup = "[Channel" + deck + "]";
    if (DDJ200Loops.braking[deck]) {
        DDJ200Loops.braking[deck] = false;
        engine.brake(deck, false);
        if (!engine.getValue(deckGroup, "play")) {
            DDJ200Loops.originalPlay(channel, control, value, status, group);
        }
    } else if (engine.getValue(deckGroup, "play")) {
        DDJ200Loops.braking[deck] = true;
        var bpm = engine.getValue(deckGroup, "bpm");
        if (bpm < 20 || bpm > 300) bpm = 120;
        var eighthNoteMs = 30000 / bpm;
        // Fit against Mixxx 2.5's alpha-beta brake to reach near-stop in
        // approximately one eighth note (factor is not a time in seconds).
        var factor = Math.max(1, Math.min(20000, 15000000 / (eighthNoteMs * eighthNoteMs)));
        engine.brake(deck, true, factor);
    } else {
        DDJ200Loops.originalPlay(channel, control, value, status, group);
    }
};
