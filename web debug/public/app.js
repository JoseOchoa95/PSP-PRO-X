const $ = id => document.getElementById(id);
const buttons = ['enable', 'preview', 'record', 'stop', 'mark', 'retry'];
const captureTypes = ['audio/webm;codecs=opus', 'audio/ogg;codecs=opus', 'audio/mp4', 'audio/webm'];
const audioSamplePeriodMs = 100;
let mode = 'idle';
let stream, context, meterTimer, recording, blobUrl, pending;
let marks = Promise.resolve();
let renderedLog = '';

async function request(url, options) {
  const response = await fetch(url, options);
  const data = await response.json();
  if (!response.ok) throw new Error(data.error || 'Error de comunicación.');
  return data;
}

const post = (url, data) => request(url, {
  method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(data),
});
const sessionUrl = (id, action) => '/api/sessions/' + id + '/' + action;
const timestamp = () => new Date().toISOString();
const needsAudio = () => $('capture-mode').value !== 'psplink';

function controls() {
  const labels = { idle: 'Sin grabación', starting: 'Preparando…', preview: 'Probando entrada',
    recording: 'Grabando', saving: 'Guardando…', pending: 'Guardado pendiente' };
  $('session-state').textContent = labels[mode];
  $('capture-mode').disabled = mode !== 'idle';
  $('enable').disabled = mode !== 'idle' || !needsAudio();
  $('device').disabled = mode !== 'idle' || !needsAudio() || $('device').options.length < 2;
  $('processing').disabled = mode !== 'idle' || !needsAudio();
  $('preview').disabled = !['idle', 'preview'].includes(mode) || !needsAudio() || !$('device').value;
  $('preview').textContent = mode === 'preview' ? 'Cerrar prueba' : 'Probar nivel';
  $('record').disabled = !['idle', 'preview'].includes(mode) || (needsAudio() && !$('device').value);
  $('stop').disabled = mode !== 'recording';
  $('mark').disabled = mode !== 'recording';
  $('retry').hidden = mode !== 'pending';
}

function setMode(value) {
  mode = value;
  controls();
}

function closeMeter() {
  clearInterval(meterTimer);
  for (const track of stream?.getTracks() ?? []) track.stop();
  stream = null;
  if (context) void context.close().catch(() => {});
  context = null;
  $('level').value = -90;
}

async function enableDevices() {
  setMode('starting');
  try {
    if (!navigator.mediaDevices?.getUserMedia || !window.MediaRecorder) {
      throw new Error('Abre la página local en un navegador compatible con grabación.');
    }
    const probe = await navigator.mediaDevices.getUserMedia({ audio: true });
    let devices;
    try {
      devices = (await navigator.mediaDevices.enumerateDevices())
        .filter(device => device.kind === 'audioinput' && !['default', 'communications'].includes(device.deviceId));
    } finally {
      for (const track of probe.getTracks()) track.stop();
    }
    const select = $('device');
    select.replaceChildren(new Option('Elige una entrada', ''));
    for (const [index, device] of devices.entries()) {
      select.add(new Option(device.label || 'Entrada ' + (index + 1), device.deviceId));
    }
    const realtek = devices.filter(device => /realtek/i.test(device.label) && !/array|matriz/i.test(device.label));
    if (realtek.length === 1) select.value = realtek[0].deviceId;
    $('audio-status').textContent = devices.length ? 'Usa Probar nivel para comprobar la señal.' : 'No hay entradas disponibles.';
  } finally {
    setMode('idle');
  }
}

function decibels(amplitude) {
  return Math.round(10 * Math.min(0, Math.max(-90, 20 * Math.log10(amplitude)))) / 10;
}

function dominantFrequency(analyser, bins, sampleRate) {
  analyser.getFloatFrequencyData(bins);
  const resolution = sampleRate / analyser.fftSize;
  const first = Math.max(1, Math.ceil(60 / resolution));
  const last = Math.min(bins.length - 2, Math.floor(5000 / resolution));
  let loudest = first;
  for (let index = first + 1; index <= last; index++) {
    if (bins[index] > bins[loudest]) loudest = index;
  }
  const [left, center, right] = bins.subarray(loudest - 1, loudest + 2);
  if (center < -75 || !Number.isFinite(center)) return null;
  const curvature = left + right - 2 * center;
  const adjustment = curvature < 0 && Number.isFinite(curvature)
    ? Math.max(-0.5, Math.min(0.5, (left - right) / (2 * curvature)))
    : 0;
  const hz = Math.round((loudest + adjustment) * resolution);
  return hz >= 60 && hz <= 5000 ? hz : null;
}

async function connectAudio() {
  const processing = $('processing').checked;
  stream = await navigator.mediaDevices.getUserMedia({
    audio: {
      deviceId: { exact: $('device').value },
      echoCancellation: processing,
      noiseSuppression: processing,
      autoGainControl: processing,
    },
  });
  stream.getAudioTracks()[0].addEventListener('ended', () => {
    if (mode === 'recording') {
      audioEnded('input-ended');
    } else if (mode === 'preview') {
      closeMeter();
      setMode('idle');
      $('audio-status').textContent = 'Se desconectó la entrada de audio.';
    }
  }, { once: true });
  context = new AudioContext();
  void context.resume().catch(() => {});
  const analyser = context.createAnalyser();
  analyser.smoothingTimeConstant = 0.15;
  const source = context.createMediaStreamSource(stream);
  source.connect(analyser);
  const data = new Float32Array(analyser.fftSize);
  const spectrum = new Float32Array(analyser.frequencyBinCount);
  const rate = context.sampleRate;
  function measure() {
    analyser.getFloatTimeDomainData(data);
    let power = 0;
    let peak = 0;
    for (const sample of data) {
      power += sample * sample;
      peak = Math.max(peak, Math.abs(sample));
    }
    const rms = decibels(Math.sqrt(power / data.length));
    $('level').value = rms;
    if (mode === 'recording' && recording.recorder && !recording.audioStop) {
      const frequency = rms > -60 ? dominantFrequency(analyser, spectrum, rate) : null;
      recording.samples.push([Math.round(performance.now() - recording.start), rms, decibels(peak), frequency]);
    }
  }
  measure();
  meterTimer = setInterval(measure, audioSamplePeriodMs);
}

async function preview() {
  if (mode === 'preview') {
    closeMeter();
    setMode('idle');
    $('audio-status').textContent = 'Prueba terminada.';
    return;
  }
  setMode('starting');
  try {
    await connectAudio();
    setMode('preview');
    $('audio-status').textContent = 'Entrada activa. Comprueba si el medidor reacciona a la PSP.';
  } catch (error) {
    closeMeter();
    setMode('idle');
    throw error;
  }
}

function mark(kind, browserAt = timestamp(), offsetMs = Math.round(performance.now() - recording.start)) {
  const url = sessionUrl(recording.id, 'mark');
  marks = marks.then(async () => {
    await post(url, { kind, browserAt, offsetMs });
    if (kind === 'x' && mode === 'recording') $('audio-status').textContent = 'Marca X guardada.';
  }).catch(error => { $('audio-status').textContent = 'No se guardó la marca. ' + error.message; });
}

async function startRecording() {
  const audio = needsAudio();
  const psplink = $('capture-mode').value !== 'audio';
  setMode('starting');
  let session;
  let recorder, finished;
  try {
    if (audio) {
      if (!stream) await connectAudio();
      const mimeType = captureTypes.find(type => MediaRecorder.isTypeSupported(type));
      recorder = mimeType ? new MediaRecorder(stream, { mimeType }) : new MediaRecorder(stream);
      const chunks = [];
      recorder.addEventListener('dataavailable', event => { if (event.data.size) chunks.push(event.data); });
      recorder.addEventListener('error', () => audioEnded('recorder-error'), { once: true });
      finished = new Promise(resolve => {
        recorder.addEventListener('stop', () => resolve(new Blob(chunks, { type: recorder.mimeType })), { once: true });
      });
    }
    session = await post('/api/sessions', {
      input: audio ? $('device').selectedOptions[0].textContent : null,
      processing: audio && $('processing').checked,
      psplink,
    });
    const start = performance.now();
    const localTime = timestamp();
    recorder?.start(1000);
    recording = { id: session.id, recorder, finished, start, psplink, samples: [] };
    marks = Promise.resolve();
    if (audio) mark('audio-start', localTime, 0);
    setMode('recording');
    $('audio-status').textContent = audio
      ? 'Grabando audio en la entrada seleccionada.'
      : 'Guardando las líneas nuevas de PSPLink.';
    $('saved-status').textContent = 'La sesión se guarda al detener.';
  } catch (error) {
    if (session) await post(sessionUrl(session.id, 'stop'), { browserAt: timestamp(), durationMs: 0 }).catch(() => {});
    closeMeter();
    setMode('idle');
    throw error;
  }
}

async function savePending() {
  setMode('saving');
  const { id, blob, browserAt, durationMs, psplink, audioStop, samples } = pending;
  try {
    await marks;
    await post(sessionUrl(id, 'stop'), { browserAt, durationMs, audio: audioStop });
    if (psplink) $('log-file').href = sessionUrl(id, 'log');
    $('metadata-file').href = sessionUrl(id, 'metadata');
    $('download-links').hidden = false;
    let audioError;
    if (blob?.size) {
      try {
        await request(sessionUrl(id, 'audio'), {
          method: 'PUT', headers: { 'Content-Type': blob.type }, body: blob,
        });
        $('audio-file').href = sessionUrl(id, 'audio');
      } catch (error) {
        audioError = error;
      }
    }
    if (blob) {
      await request(sessionUrl(id, 'audio-log'), {
        method: 'PUT', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ samples }),
      });
      $('audio-log-file').href = sessionUrl(id, 'audio-log');
    }
    if (audioError) throw audioError;
    if (blob?.size) {
      $('saved-status').textContent = psplink ? 'Audio, logs y marcas guardados.' : 'Audio, log y marcas guardados.';
    } else if (!blob) {
      $('saved-status').textContent = 'Log de PSPLink y marcas guardados.';
    } else {
      $('saved-status').textContent = psplink
        ? 'Logs y marcas guardados. No se generó audio.'
        : 'Log de audio y marcas guardados. No se generó audio.';
    }
    pending = null;
    setMode('idle');
  } catch (error) {
    $('saved-status').textContent = 'No se completó el guardado. ' + error.message;
    setMode('pending');
  }
}

function finishAudio(reason, browserAt = timestamp(), offsetMs = Math.round(performance.now() - recording.start)) {
  if (!recording.recorder || recording.audioStop) return;
  recording.audioStop = { reason, browserAt, offsetMs };
  if (recording.recorder.state !== 'inactive') recording.recorder.stop();
  closeMeter();
}

function audioEnded(reason) {
  if (mode !== 'recording' || recording.audioStop) return;
  finishAudio(reason);
  if (recording.psplink) $('audio-status').textContent = 'Terminó el audio. PSPLink sigue grabando.';
  else void stopRecording().catch(showAudioError);
}

async function stopRecording() {
  if (mode !== 'recording') return;
  const { id, recorder, finished, start, psplink, samples } = recording;
  const browserAt = timestamp();
  const durationMs = Math.round(performance.now() - start);
  setMode('saving');
  finishAudio('stopped', browserAt, durationMs);
  const blob = recorder ? await finished : null;
  const audioStop = recording.audioStop;
  recording = null;
  if (blobUrl) URL.revokeObjectURL(blobUrl);
  blobUrl = blob?.size ? URL.createObjectURL(blob) : null;
  $('playback').hidden = !blobUrl;
  if (blobUrl) $('playback').src = blobUrl;
  else $('playback').removeAttribute('src');
  $('audio-file').hidden = !blobUrl;
  $('audio-log-file').hidden = !blob;
  $('log-file').hidden = !psplink;
  if (blobUrl) {
    const extension = { 'audio/webm': 'webm', 'audio/ogg': 'ogg', 'audio/mp4': 'm4a', 'audio/wav': 'wav' }[blob.type.split(';')[0]];
    $('audio-file').href = blobUrl;
    $('audio-file').download = 'audio.' + (extension || 'bin');
  }
  $('log-file').removeAttribute('href');
  $('audio-log-file').removeAttribute('href');
  $('metadata-file').removeAttribute('href');
  $('download-links').hidden = false;
  $('audio-status').textContent = 'Grabación detenida.';
  pending = { id, blob, browserAt, durationMs, psplink, audioStop, samples };
  await savePending();
}

function showAudioError(error) {
  $('audio-status').textContent = error.message;
}

async function pollLog() {
  try {
    const { source, lines, lastLineAt, receiver } = await request('/api/log');
    $('log-source').textContent = source || 'Sin archivo de captura';
    const elapsed = lastLineAt ? Date.now() - Date.parse(lastLineAt) : Infinity;
    $('last-line').textContent = lastLineAt ? new Date(lastLineAt).toLocaleTimeString() : '';
    $('receiver').textContent = elapsed < 5000 ? 'Recibiendo líneas.' : receiver;
    const text = lines.join('\n');
    if (renderedLog !== text) {
      const log = $('log');
      const follow = log.scrollHeight - log.scrollTop - log.clientHeight < 32;
      log.textContent = renderedLog = text;
      if (follow) log.scrollTop = log.scrollHeight;
    }
  } catch {
    $('receiver').textContent = 'Se perdió la conexión con el servidor web.';
  } finally {
    setTimeout(pollLog, 750);
  }
}

const actions = { enable: enableDevices, preview, record: startRecording, stop: stopRecording,
  retry: savePending, mark: () => {
    mark('x');
    $('audio-status').textContent = 'Marcando X en la sesión.';
  } };
for (const name of buttons) $(name).addEventListener('click', () => {
  Promise.resolve(actions[name]()).catch(showAudioError);
});
$('device').addEventListener('change', controls);
$('capture-mode').addEventListener('change', () => {
  $('audio-status').textContent = needsAudio()
    ? 'Selecciona la entrada que quieres grabar.'
    : 'La sesión guardará solo las líneas de PSPLink y las marcas.';
  controls();
});
controls();
void pollLog();
