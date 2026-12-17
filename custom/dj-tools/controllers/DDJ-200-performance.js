var DDJ200Performance = {};
DDJ200Loops.performanceMode = true;
DDJ200Performance.init = function() {};
DDJ200Performance.shutdown = function() {};
DDJ200Performance.originalToggleDeck = DDJ200.toggleDeck;
DDJ200.toggleDeck = function(channel, control, value, status, group) {
    var side = script.deckFromGroup(group);
    var previous = DDJ200.vDeckNo[side];
    DDJ200Performance.originalToggleDeck.apply(DDJ200, arguments);
    var selected = DDJ200.vDeckNo[side];
    if ((side === 1 || side === 2) && selected !== previous) {
        engine.setValue(DDJ200Loops.reverse(side), "parameter1", 0);
        var unit = DDJ200Loops.unit(side);
        for (var deck = 1; deck <= 4; ++deck) {
            engine.setValue(unit, "group_[Channel" + deck + "]_enable", deck === selected ? 1 : 0);
        }
        DDJ200Loops.refreshDeck("[Channel" + selected + "]");
    }
};
