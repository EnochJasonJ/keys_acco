import { useCallback, useEffect, useRef, useState } from 'react';
import type { ReactNode } from 'react';
import { createRoot } from 'react-dom/client';
import { initialState, sections, sendCommand, sendShortcut, subscribe, sectionLabels } from './bridge';
import type { Command, Transport } from './bridge';
import { Arrange } from './Arrange';
import { CompositionView } from './CompositionView';
import type { PartDestination } from './CompositionView';
import { PluginBrowser } from './PluginBrowser';
import { Icon } from './Icon';
import './transport.css';

function keyLabel(code: number) {
  return code === 32 ? 'Space' : String.fromCharCode(code);
}

function TempoButton({ disabled, onStep, children, label }: {
  disabled: boolean; onStep: () => void; children: ReactNode; label: string;
}) {
  const timer = useRef<number | undefined>(undefined);

  function stop() {
    if (timer.current !== undefined) window.clearTimeout(timer.current);
    timer.current = undefined;
  }

  useEffect(() => {
    if (disabled) stop();
    window.addEventListener('blur', stop);
    return () => { stop(); window.removeEventListener('blur', stop); };
  }, [disabled]);

  return <button className="icon-button" disabled={disabled} aria-label={label} title={label}
    onPointerDown={event => {
      if (event.button !== 0) return;
      event.currentTarget.setPointerCapture(event.pointerId);
      onStep();
      const repeat = () => {
        onStep();
        timer.current = window.setTimeout(repeat, 90);
      };
      timer.current = window.setTimeout(repeat, 350);
    }}
    onPointerUp={stop} onPointerCancel={stop} onLostPointerCapture={stop}
    onClick={event => { if (event.detail === 0) onStep(); }}>
    {children}
  </button>;
}

function App() {
  const [state, setState] = useState<Transport>();
  const [error, setError] = useState('');
  const [recordSlot, setRecordSlot] = useState<HTMLDivElement | null>(null);
  const store = useRef<Transport | undefined>(undefined);
  const [partDestination, setPartDestination] = useState<PartDestination>();
  const [composing, setComposing] = useState(false);
  const compositionOpen = useRef(false);
  const pluginBrowserOpen = useRef(false);
  const [browsing, setBrowsing] = useState(false);
  function showPluginBrowser(next: boolean) {
    pluginBrowserOpen.current = next;
    setBrowsing(next);
  }
  function showComposition(next: boolean) {
    compositionOpen.current = next;
    setComposing(next);
  }

  useEffect(() => {
    let disposed = false;
    const receive = (next: Transport) => {
      if (!disposed && (!store.current || next.revision > store.current.revision)) {
        store.current = next;
        setState(next);
      }
    };
    const fail = (reason: unknown) => {
      if (!disposed) setError(reason instanceof Error ? reason.message : String(reason));
    };
    let stop = () => {};
    try {
      stop = subscribe(receive);
      void initialState().then(receive, fail);
    } catch (reason) {
      fail(reason);
    }

    function keyDown(event: KeyboardEvent) {
      const target = event.target;
      if (compositionOpen.current || pluginBrowserOpen.current || !store.current || event.isComposing || event.altKey || event.ctrlKey || event.metaKey || event.shiftKey
          || (target instanceof Element && target.closest('input, textarea, select, [contenteditable]')))
        return;
      if (event.key.length !== 1) return;
      const code = event.key.toUpperCase().charCodeAt(0);
      const match = (Object.keys(store.current.shortcuts) as Command[])
        .find(command => store.current?.shortcuts[command] === code);
      if (!match) return;
      event.preventDefault();
      if (!event.repeat || match === 'TEMPO_UP' || match === 'TEMPO_DOWN')
        void sendShortcut(code, event.repeat).catch(fail);
    }

    window.addEventListener('keydown', keyDown, true);
    return () => {
      disposed = true;
      stop();
      window.removeEventListener('keydown', keyDown, true);
    };
  }, []);

  function send(command: Command) {
    setError('');
    void sendCommand(command).catch(reason => setError(String(reason.message ?? reason)));
  }

  function hint(command: Command) {
    const code = state?.shortcuts[command];
    return code ? <kbd>{keyLabel(code)}</kbd> : null;
  }

  const replacePart = useCallback((destination: PartDestination) => {
    setPartDestination(destination);
    showComposition(true);
  }, []);

  const status = state?.countingIn ? 'Count-in' : state?.recording ? 'Recording'
    : state?.playing ? 'Playing' : 'Stopped';
  const next = state?.queued ?? (state?.playing && state.active !== state.selected ? state.selected : null);

  if (browsing) return <PluginBrowser close={() => showPluginBrowser(false)} />;
  if (composing) return <CompositionView destination={partDestination} close={() => { setPartDestination(undefined); showComposition(false); }} />;

  return (
    <main>
      <div className="control-deck">
        <section className="transport" aria-label="Transport controls">
          <div className="transport-buttons">
            <button className="primary icon-button" onClick={() => send('START_STOP')} disabled={!state}
              data-running={state?.playing || state?.recording}
              aria-label={state?.playing || state?.recording ? 'Stop' : 'Play'}
              title={(state?.playing || state?.recording ? 'Stop' : 'Play')
                + (state?.shortcuts.START_STOP ? ' · ' + keyLabel(state.shortcuts.START_STOP) : '')}>
              <Icon name={state?.playing || state?.recording ? 'stop' : 'play'} />
            </button>
            <div ref={setRecordSlot} className="record-slot" />
          </div>
          <div className="metrics" aria-label="Musical position and tempo">
            <span><strong>{state?.bar ? String(state.bar).padStart(2, '0') : '—'}<i>.</i>{state?.beat || '—'}</strong><small>BAR · BEAT</small></span>
            <span><strong>{state?.bpm ?? '—'}</strong><small>BPM</small></span>
            <span className="deck-status"><strong>{state ? status : error ? 'Unavailable' : 'Connecting'}</strong><small>TRANSPORT</small></span>
          </div>
          <div className="tempo" aria-label="Tempo adjustment">
            <TempoButton disabled={!state || state.recording} onStep={() => send('TEMPO_DOWN')}
              label={'Tempo down' + (state?.shortcuts.TEMPO_DOWN ? ' · ' + keyLabel(state.shortcuts.TEMPO_DOWN) : '')}><Icon name="minus" /></TempoButton>
            <TempoButton disabled={!state || state.recording} onStep={() => send('TEMPO_UP')}
              label={'Tempo up' + (state?.shortcuts.TEMPO_UP ? ' · ' + keyLabel(state.shortcuts.TEMPO_UP) : '')}><Icon name="plus" /></TempoButton>
          </div>
        </section>
        <section className="section-strip" aria-label="Arranger sections">
          <button onClick={() => showPluginBrowser(true)}>Plugin Browser</button>
          <button onClick={() => showComposition(true)}><Icon name="piano" /> MIDI Project</button>
          <div className="sections">
            {sections.map(section => {
              const needsPlayback = section === 'FILL' || section === 'BREAK' || section === 'ENDING';
              const disabled = !state || state.recording || (needsPlayback && (!state.playing || state.active === 'ENDING'));
              return <button key={section} onClick={() => send(section)} disabled={disabled}
                data-active={state?.active === section || (!state?.playing && state?.selected === section)}
                data-pending={next === section}>
                {sectionLabels[section]} {hint(section)}
              </button>;
            })}
          </div>
          {next && <span className="section-status">Next: {sectionLabels[next]}</span>}
        </section>
      </div>
      <Arrange transport={state} recordSlot={recordSlot} replace={replacePart} />
      {(error || state?.error) && <p className="error" role="alert">{error || state?.error}</p>}
    </main>
  );
}

createRoot(document.getElementById('root')!).render(<App />);
