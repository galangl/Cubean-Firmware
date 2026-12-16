/* Cubean local layout editor. Only DOM/layout preferences change here: no control commands. */
(function (global) {
  'use strict';
  const KEY = 'cubean.layout.v1';
  const IDS = ['metrics', 'graph', 'heatfan', 'drumcool', 'milestones'];
  const ZONES = ['top', 'left', 'right', 'bottom'];
  const TITLES = { metrics: 'Temperature & timer', graph: 'Roast graph', heatfan: 'Heat & fan', drumcool: 'Drum & cooling', milestones: 'Roast milestones' };
  const ALLOWED = Object.fromEntries(IDS.map(id => [id, id === 'milestones' ? ['top', 'bottom'] : ZONES]));
  const DEFAULTS = {
    desktop: { top: [], left: ['heatfan', 'drumcool'], right: ['metrics', 'graph'], bottom: ['milestones'] },
    mobile: { top: ['metrics'], left: ['graph'], right: ['heatfan', 'drumcool'], bottom: ['milestones'] }
  };
  const copy = value => JSON.parse(JSON.stringify(value));
  function valid(layout) {
    if (!layout || typeof layout !== 'object' || Array.isArray(layout)) return false;
    const seen = new Set();
    for (const zone of ZONES) {
      if (!Array.isArray(layout[zone]) || layout[zone].length > IDS.length) return false;
      for (const id of layout[zone]) {
        if (!IDS.includes(id) || seen.has(id) || !ALLOWED[id].includes(zone)) return false;
        seen.add(id);
      }
    }
    return seen.size === IDS.length;
  }
  function read() {
    try {
      const raw = localStorage.getItem(KEY);
      const data = raw && raw.length < 4096 ? JSON.parse(raw) : null;
      return Object.fromEntries(['desktop', 'mobile'].map(profile => [profile,
        data?.version === 1 && valid(data[profile]) ? copy(data[profile]) : copy(DEFAULTS[profile])
      ]));
    } catch { return copy(DEFAULTS); }
  }

  function create({ onChange, onEditingChange, notify }) {
    const $ = s => document.querySelector(s);
    const board = $('#layoutBoard');
    const media = matchMedia('(max-width: 760px)');
    let profile = media.matches ? 'mobile' : 'desktop';
    let saved = read(), draft = copy(saved[profile]), editing = false, idle = false;
    let selected = null, drag = null, suppressClick = false, pendingStorage = false;
    const cards = Object.fromEntries(IDS.map(id => [id, board.querySelector(`[data-module="${id}"]`)]));
    const zones = Object.fromEntries(ZONES.map(zone => [zone, board.querySelector(`[data-zone="${zone}"]`)]));
    function zoneName(zone) {
      return ({ top: 'Top area', left: profile === 'mobile' ? 'Upper area' : 'Left area', right: profile === 'mobile' ? 'Lower area' : 'Right area', bottom: 'Bottom area' })[zone];
    }
    function announce(message) { $('#layoutStatus').textContent = message; }
    function zoneOf(id) { return ZONES.find(zone => draft[zone].includes(id)); }
    function showTargets() {
      for (const zone of ZONES) {
        const compatible = !selected || ALLOWED[selected].includes(zone);
        zones[zone].classList.toggle('compatible', !!selected && compatible);
        zones[zone].classList.toggle('incompatible', !!selected && !compatible);
        const target = zones[zone].querySelector('.zone-target');
        target.disabled = !editing || !selected || !compatible;
        target.textContent = selected ? compatible ? `Move ${TITLES[selected]} here` : 'Milestones need a full-width area' : 'Select a section or drag it here';
      }
      for (const id of IDS) {
        cards[id].classList.toggle('selected-module', selected === id);
        cards[id].querySelector('.drag-handle').setAttribute('aria-pressed', String(selected === id));
      }
    }
    function apply() {
      const focused = board.contains(document.activeElement) ? document.activeElement : null;
      const graphZone = zoneOf('graph');
      board.dataset.graphZone = graphZone;
      board.dataset.profile = profile;
      board.classList.toggle('editing', editing);
      document.body.classList.toggle('customizing', editing);
      for (const zone of ZONES) {
        const area = zones[zone];
        const contents = area.querySelector('.zone-contents');
        draft[zone].forEach(id => contents.append(cards[id]));
        area.classList.toggle('is-empty', draft[zone].length === 0);
        area.querySelector('.zone-title').textContent = zoneName(zone);
      }
      for (const id of IDS) {
        const card = cards[id], current = zoneOf(id), index = draft[current].indexOf(id);
        card.querySelector('.drag-handle').disabled = !editing;
        const select = card.querySelector('.move-select');
        for (const option of select.options) if (option.value) option.textContent = zoneName(option.value);
        select.value = current;
        select.disabled = !editing;
        card.querySelector('[data-order="up"]').disabled = !editing || index === 0;
        card.querySelector('[data-order="down"]').disabled = !editing || index === draft[current].length - 1;
      }
      $('#customizeLayout').hidden = editing;
      $('#layoutActions').hidden = !editing;
      $('#layoutInstructions').hidden = !editing;
      $('#layoutProfile').textContent = profile === 'mobile' ? 'Mobile layout' : 'Desktop layout';
      showTargets();
      if(focused && !focused.disabled) focused.focus({preventScroll:true});
      onChange();
    }
    function choose(id) {
      if (!editing || !idle || !IDS.includes(id)) return;
      selected = id;
      showTargets();
      announce(`${TITLES[id]} selected. Choose a highlighted area, or use Move to.`);
    }
    function clearDrag() {
      if (drag) {
        const active=drag; drag=null;
        active.ghost?.remove();
        try { if (active.handle.hasPointerCapture(active.pointerId)) active.handle.releasePointerCapture(active.pointerId); } catch {}
      }
      board.querySelectorAll('.drop-active,.drop-before').forEach(e => e.classList.remove('drop-active', 'drop-before'));
      board.classList.remove('dragging');
    }
    function move(id, target, before = null) {
      if (!editing || !idle || !IDS.includes(id) || !ZONES.includes(target) || !ALLOWED[id].includes(target)) return false;
      if (id === before) return false;
      const from = zoneOf(id);
      draft[from] = draft[from].filter(value => value !== id);
      const index = before ? draft[target].indexOf(before) : -1;
      draft[target].splice(index < 0 ? draft[target].length : index, 0, id);
      selected = null;
      apply();
      announce(`${TITLES[id]} moved to ${zoneName(target).toLowerCase()}. Save layout to keep this arrangement.`);
      return true;
    }
    function endEdit(message) {
      clearDrag(); selected = null; editing = false;
      draft = copy(saved[profile]);
      apply(); announce(message); onEditingChange();
    }
    function cancel(message = 'Changes cancelled. Your saved layout is restored.') {
      if (!editing) return;
      endEdit(message);
    }
    function begin() {
      if (!idle || editing) return;
      saved = read(); draft = copy(saved[profile]); editing = true; selected = null;
      apply(); announce('Drag the six-dot handles, or select a section and choose a highlighted area.');
      onEditingChange();
    }
    function save() {
      if (!editing || !idle || !valid(draft)) return;
      // Preserve the other screen-size profile, including changes made in another tab.
      const profiles = read(); profiles[profile] = copy(draft);
      try { localStorage.setItem(KEY, JSON.stringify({ version: 1, ...profiles })); }
      catch { announce('Browser storage is unavailable. Layout was not saved; allow site storage or Cancel.'); return; }
      saved = profiles; pendingStorage = false;
      endEdit(`${profile === 'mobile' ? 'Mobile' : 'Desktop'} layout saved in this browser.`);
    }
    function update(canEdit) {
      idle = !!canEdit;
      $('#customizeLayout').disabled = !idle;
      $('#customizeLayout').title = idle ? 'Rearrange your dashboard' : 'Connect and finish roasting/cooling with all outputs off before customizing';
      if (editing && !idle) {
        cancel('Editing ended because the roaster became active or the connection was lost. Saved layout restored.');
        notify('Layout editing stopped. Your saved layout is restored.');
      }
      if (pendingStorage && idle && !editing) {
        saved = read(); draft = copy(saved[profile]); pendingStorage = false; apply();
      }
    }

    // Handles are separate from the control buttons, so a move never triggers a roast action.
    for (const id of IDS) {
      const card = cards[id];
      const heading = document.createElement('div'); heading.className = 'module-heading';
      const handle = document.createElement('button'); handle.type = 'button'; handle.className = 'drag-handle'; handle.textContent = '⠿';
      handle.setAttribute('aria-label', `Pick up ${TITLES[id]}`); handle.setAttribute('aria-pressed', 'false'); handle.title = 'Drag or select this section';
      const title = document.createElement('h2'); title.textContent = TITLES[id];
      heading.append(handle, title); card.prepend(heading);
      const options = document.createElement('div'); options.className = 'move-options';
      const label = document.createElement('label'); label.textContent = 'Move to';
      const select = document.createElement('select'); select.className = 'move-select'; select.setAttribute('aria-label', `Move ${TITLES[id]} to`);
      for (const zone of ALLOWED[id]) { const option = document.createElement('option'); option.value = zone; option.textContent = zoneName(zone); select.append(option); }
      label.append(select); options.append(label);
      for (const direction of ['up', 'down']) {
        const button = document.createElement('button'); button.type = 'button'; button.dataset.order = direction;
        button.textContent = direction === 'up' ? '↑' : '↓'; button.setAttribute('aria-label', `Move ${TITLES[id]} ${direction} within area`);
        button.onclick = () => {
          if (!editing || !idle) return;
          const zone = zoneOf(id), index = draft[zone].indexOf(id), next = index + (direction === 'up' ? -1 : 1);
          if (next < 0 || next >= draft[zone].length) return;
          [draft[zone][index], draft[zone][next]] = [draft[zone][next], draft[zone][index]];
          apply(); announce(`${TITLES[id]} moved ${direction}. Save layout to keep this arrangement.`);
        };
        options.append(button);
      }
      card.append(options);
      select.onchange = () => move(id, select.value);
      handle.addEventListener('click', () => { if (suppressClick) { suppressClick = false; return; } choose(id); });
      handle.addEventListener('pointerdown', event => {
        if (!editing || !idle || event.button !== 0 || !event.isPrimary) return;
        suppressClick = false; choose(id);
        drag = { id, pointerId: event.pointerId, handle, startX: event.clientX, startY: event.clientY, active: false, target: null, before: null };
        handle.setPointerCapture(event.pointerId);
      });
      handle.addEventListener('pointermove', event => {
        if (!drag || drag.pointerId !== event.pointerId) return;
        if (!drag.active && Math.hypot(event.clientX - drag.startX, event.clientY - drag.startY) < 8) return;
        event.preventDefault();
        if (!drag.active) {
          drag.active = true; board.classList.add('dragging');
          drag.ghost = document.createElement('div'); drag.ghost.className = 'layout-ghost'; drag.ghost.textContent = `⠿  ${TITLES[id]}`; document.body.append(drag.ghost);
        }
        drag.ghost.style.left = `${Math.max(8, Math.min(innerWidth - 240, event.clientX + 14))}px`;
        drag.ghost.style.top = `${Math.min(innerHeight - 62, event.clientY + 14)}px`;
        const area = document.elementFromPoint(event.clientX, event.clientY)?.closest('[data-zone]');
        const target = area?.dataset.zone;
        board.querySelectorAll('.drop-active,.drop-before').forEach(e => e.classList.remove('drop-active', 'drop-before'));
        drag.target = target && ALLOWED[id].includes(target) ? target : null; drag.before = null;
        if (drag.target) {
          area.classList.add('drop-active');
          const before = [...area.querySelector('.zone-contents').children].find(e => e.dataset.module !== id && event.clientY < e.getBoundingClientRect().top + e.getBoundingClientRect().height / 2);
          if (before) { drag.before = before.dataset.module; before.classList.add('drop-before'); }
        }
        // Let users reach lower slots during a long drag; controls remain fixed above.
        if (event.clientY > innerHeight - 64) window.scrollBy(0, 18);
        else if (event.clientY < 110) window.scrollBy(0, -18);
      });
      handle.addEventListener('pointerup', event => {
        if (!drag || drag.pointerId !== event.pointerId) return;
        const { active, target, before } = drag;
        clearDrag();
        if (active) {
          suppressClick = true;
          if (!target || !move(id, target, before)) { selected = null; showTargets(); announce('No compatible area selected. Section kept in place.'); }
        }
      });
      handle.addEventListener('pointercancel', () => { clearDrag(); selected = null; showTargets(); });
      handle.addEventListener('lostpointercapture', () => { if (drag?.handle === handle) { clearDrag(); selected = null; showTargets(); } });
    }
    for (const zone of ZONES) zones[zone].querySelector('.zone-target').onclick = () => { if (selected) move(selected, zone); };
    $('#customizeLayout').onclick = begin;
    $('#saveLayout').onclick = save;
    $('#cancelLayout').onclick = () => cancel();
    $('#resetLayout').onclick = () => { if (!editing || !idle) return; clearDrag(); selected = null; draft = copy(DEFAULTS[profile]); apply(); announce('Default layout restored. Save to keep it, or Cancel to return to your saved layout.'); };
    document.addEventListener('keydown', event => {
      if (event.key !== 'Escape' || !editing) return;
      if (drag || selected) { clearDrag(); selected = null; showTargets(); announce('Move cancelled.'); }
      else cancel();
      event.preventDefault();
    });
    media.addEventListener('change', () => {
      const nextProfile = media.matches ? 'mobile' : 'desktop';
      if (nextProfile === profile) return;
      const wasEditing = editing; clearDrag(); selected = null; editing = false;
      profile = nextProfile; saved = read(); draft = copy(saved[profile]); apply(); onEditingChange();
      if (wasEditing) { announce('Screen size changed. Unsaved edits cancelled; saved layout loaded.'); notify('Screen size changed; unsaved layout edits were cancelled.'); }
    });
    window.addEventListener('storage', event => {
      if (event.key !== KEY && event.key !== null) return;
      if (editing) { saved = read(); announce('Another tab changed a saved layout. Save replaces this profile; Cancel loads the saved version.'); }
      else { pendingStorage = true; update(idle); }
    });
    window.addEventListener('beforeunload', event => { if (editing) { event.preventDefault(); event.returnValue = ''; } });
    apply();
    return { get editing() { return editing; }, update, cancel };
  }
  global.CubeanLayout = { create };
})(window);
