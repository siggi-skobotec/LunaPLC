// SPDX-License-Identifier: Apache-2.0

export function letterColor(background) {
  const r = Number.parseInt(background.slice(1, 3), 16);
  const g = Number.parseInt(background.slice(3, 5), 16);
  const b = Number.parseInt(background.slice(5, 7), 16);
  const brightness = (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255;
  const spread = (Math.max(r, g, b) - Math.min(r, g, b)) / 255;
  if (spread < 0.15 && brightness >= 0.30 && brightness <= 0.60) return '#f00';

  const linear = channel => {
    const srgb = channel / 255;
    return srgb <= 0.04045 ? srgb / 12.92 : ((srgb + 0.055) / 1.055) ** 2.4;
  };
  const luminance = 0.2126 * linear(r) + 0.7152 * linear(g) + 0.0722 * linear(b);
  const contrastWithBlack = (luminance + 0.05) / 0.05;
  const contrastWithWhite = 1.05 / (luminance + 0.05);
  return contrastWithBlack >= contrastWithWhite ? '#000' : '#fff';
}

export function mount(root) {
  const body = root.querySelector('tbody');
  const form = root.querySelector('form');
  const time = form.querySelector('input');
  const start = form.querySelector('button[type="submit"]');
  const stop = form.querySelector('.simulation-stop');
  const status = root.querySelector('.simulation-panel output');
  const regular = root.querySelector('.regular-mode');
  const choice = root.querySelector('.preview-choice');
  const previewStart = root.querySelector('.preview-start');
  const previewStatus = root.querySelector('.preview-status');
  const testStart = root.querySelector('.led-test-start');
  const testStop = root.querySelector('.led-test-stop');
  const testStatus = root.querySelector('.led-test-panel output');
  const testPhases = ['LED-Test aus', 'Weiße Zeilen ↓', 'Rote Spalten →',
    'Grüne Spalten ←', 'Blaue Spalten →', 'Dauerlauf · Regenbogen mit Feuer-Shader',
    'Start · Schwarzbild', 'Start · Erste Zeile', 'Start · Rainbow Wave'];
  const controller = new AbortController();
  const cells = [];
  let connectionNote = 'Uhrstatus wird abgerufen …';
  let requestPending = false;
  let commandPending = false;
  let snapshot = null;
  let commandKind = '';
  let commandError = '';
  let awaitingMode = null;
  let awaitingUntil = 0;

  function updateControls() {
    const supported = snapshot?.data.simulation_supported;
    const minute = snapshot?.data.simulation_minute;
    const active = supported && minute !== null;
    const phase = snapshot?.data.led_test_phase;
    const testAvailable = Number.isInteger(phase);
    const testActive = testAvailable && phase > 0;
    const preview = snapshot?.data.preview;
    const available = supported && testAvailable && preview;
    const normal = available && !active && !testActive;
    if (awaitingMode && (awaitingMode === 'clock' ? normal :
        active && preview?.animation === awaitingMode && preview.phase === 'countdown')) {
      awaitingMode = null;
    }
    if (awaitingMode && Date.now() >= awaitingUntil) {
      awaitingMode = null;
      commandError = 'Die Uhr hat den Wechsel noch nicht bestätigt.';
    }
    const commissioning = testAvailable && phase >= 6;
    const busy = commissioning || commandPending || Boolean(awaitingMode);
    regular.disabled = !available || normal || busy;
    choice.disabled = previewStart.disabled = !available || busy;
    time.disabled = start.disabled = !supported || testActive || busy;
    stop.disabled = !active || busy;
    testStart.disabled = !testAvailable || testActive || active || busy;
    testStop.disabled = !testActive || busy;
    start.textContent = active ? 'Simulationszeit setzen' : 'Simulation starten';
    const pad = part => String(part).padStart(2, '0');
    const seconds = Number.isInteger(preview?.second) ? ':' + pad(preview.second) : '';
    const clock = active ? pad(Math.floor(minute / 60)) + ':' + pad(minute % 60) + seconds : '';
    const name = Array.from(choice.options).find(option => option.value === preview?.animation)?.textContent;
    let message = !snapshot ? connectionNote :
      snapshot.connection?.state !== 'online' ? 'Keine Verbindung zur Uhr. Automatischer Neuversuch …' :
      !supported || !testAvailable ? 'Die Uhr ist verbunden. Anzeigestatus fehlt noch.' :
      !preview ? 'Die Uhr liefert keinen aktuellen Übergangsstatus.' :
      (testActive ? 'LED-Test aktiv' : active ? 'Simulation · ' + clock : 'Regelbetrieb aktiv');
    if (commissioning) {
      message = testPhases[phase];
    } else if (active && name) {
      if (!busy && choice.value !== preview.animation) choice.value = preview.animation;
      const stage = preview.phase === 'countdown' ? 'Start in ' + (60 - preview.second) + ' s'
        : preview.phase === 'transition' ? 'Übergang läuft' : 'Halteanimation';
      message = clock + ' · ' + name + ' · ' + stage;
    } else if (available) {
      message += ' · Die Auswahl startet die Simulation mit 5 s Vorlauf.';
    }
    previewStatus.textContent = available && !commissioning && commandKind === 'control' && (commandError || busy)
      ? commandError || 'Wechsel angefordert …' : message;
    status.textContent = (commandKind === 'simulation' && commandError) || (active
      ? 'Simulation aktiv · ' + clock
      : supported ? 'Simulation aus' : 'Simulation nicht verfügbar');
    testStatus.textContent = (commandKind === 'led-test' && commandError) ||
      (testAvailable ? testPhases[phase] : 'LED-Test nicht verfügbar');
  }

  async function send(kind, values) {
    if (!snapshot || commandPending || awaitingMode) return;
    commandPending = true;
    commandKind = kind;
    commandError = '';
    updateControls();
    try {
      const response = await fetch('/api/v1/word-clock/' + kind, {
        method: 'POST', signal: controller.signal, headers: {'Content-Type': 'application/json'},
        body: JSON.stringify({target_session: snapshot.connection.session_id,
          generation: snapshot.generation, ...values})
      });
      if (!response.ok && kind === 'control') throw new Error('Betriebsart konnte nicht gewechselt werden.');
      if (kind === 'control') {
        awaitingMode = values.mode;
        awaitingUntil = Date.now() + 4000;
      }
      if (!response.ok) throw new Error(kind === 'led-test'
        ? 'Der LED-Test konnte nicht umgestellt werden.'
        : 'Die Simulation konnte nicht umgestellt werden.');
    } catch (error) {
      if (!controller.signal.aborted) commandError = error.message;
    } finally {
      commandPending = false;
      if (!controller.signal.aborted) updateControls();
    }
  }

  const preview = () => void send('control', {mode: choice.value});
  choice.addEventListener('change', preview, {signal: controller.signal});
  previewStart.addEventListener('click', preview, {signal: controller.signal});
  regular.addEventListener('click', () => void send('control', {mode: 'clock'}), {signal: controller.signal});
  form.addEventListener('submit', event => {
    event.preventDefault();
    if (start.disabled || !form.reportValidity()) return;
    const [hour, minute] = time.value.split(':').map(Number);
    void send('simulation', {minute: hour * 60 + minute});
  }, {signal: controller.signal});
  stop.addEventListener('click', () => void send('simulation', {minute: null}), {signal: controller.signal});
  testStart.addEventListener('click', () => void send('led-test', {enabled: true}), {signal: controller.signal});
  testStop.addEventListener('click', () => void send('led-test', {enabled: false}), {signal: controller.signal});

  function update(matrix, colors) {
    if (!cells.length) {
      for (const letters of matrix) {
        const row = body.insertRow();
        for (const letter of letters) {
          const cell = row.insertCell();
          cell.textContent = letter === ' ' ? '\u00a0' : letter;
          cells.push(cell);
        }
      }
    }
    cells.forEach((cell, index) => {
      const background = colors?.[index] ?? '#000000';
      cell.style.backgroundColor = background;
      cell.style.color = letterColor(background);
    });
  }

  async function refresh() {
    if (requestPending) return;
    requestPending = true;
    const request = new AbortController();
    const cancel = () => request.abort();
    const timeout = setTimeout(cancel, 3500);
    controller.signal.addEventListener('abort', cancel, {once: true});
    try {
      const response = await fetch('/api/v1/word-clock', {signal: request.signal, cache: 'no-store'});
      if (!response.ok) throw new Error('Matrix unavailable');
      const next = await response.json();
      if (!controller.signal.aborted) {
        snapshot = next;
        update(next.data.matrix, next.data.colors);
        updateControls();
      }
    } catch {
      if (!controller.signal.aborted) {
        snapshot = null;
        connectionNote = 'Monitor nicht erreichbar. Automatischer Neuversuch …';
        if (cells.length) update([], null);
        updateControls();
      }
    } finally {
      clearTimeout(timeout);
      controller.signal.removeEventListener('abort', cancel);
      requestPending = false;
    }
  }

  updateControls();
  const timer = setInterval(refresh, 1000);
  void refresh();
  return () => {
    clearInterval(timer);
    controller.abort();
  };
}
