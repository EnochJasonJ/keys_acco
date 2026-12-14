import { useEffect, useState } from 'react';
import { getNativeFunction } from '@juce-native';
import './plugins.css';

type Plugin = { id: string; name: string; vendor: string; format: 'VST3' | 'AU'; instrument: boolean; location: string };
type Failure = { format: string; candidate: string; error: string };
type Catalog = {
  ok: boolean; version: 1; error?: string; running: boolean; cached: boolean;
  completed: number; total: number; candidate: string; cacheError: string;
  items: Plugin[]; failures: Failure[];
};

const native = getNativeFunction('keysRequest');

async function getCatalog(action: 'status' | 'scan') {
  const result = await native(1, { type: 'plugins', version: 1, action }) as Catalog | undefined;
  if (!result?.ok || result.version !== 1 || !Array.isArray(result.items) || !Array.isArray(result.failures))
    throw new Error(result?.error || 'Keys returned an invalid plugin catalogue');
  return result;
}

export function PluginBrowser({ close, selectInstrument, selectBuiltIn }: {
  close: () => void;
  selectInstrument?: (plugin: Plugin) => void;
  selectBuiltIn?: (instrument: 'bass' | 'drums') => void;
}) {
  const [catalog, setCatalog] = useState<Catalog>();
  const [error, setError] = useState('');
  const [scanning, setScanning] = useState(false);
  const [search, setSearch] = useState('');
  const [format, setFormat] = useState('');
  const [kind, setKind] = useState('');

  useEffect(() => {
    let closed = false;
    let timer: number | undefined;
    const update = async () => {
      try {
        const next = await getCatalog('status');
        if (closed) return;
        setCatalog(next);
        if (next.running) timer = window.setTimeout(() => void update(), 350);
      } catch (reason) {
        if (!closed) setError(String((reason as Error).message));
      }
    };
    void update();
    return () => { closed = true; window.clearTimeout(timer); };
  }, [scanning]);

  async function scan() {
    setError('');
    try {
      setCatalog(await getCatalog('scan'));
      setScanning(previous => !previous);
    } catch (reason) {
      setError(String((reason as Error).message));
    }
  }

  const needle = search.trim().toLowerCase();
  const visible = (catalog?.items ?? []).filter(item =>
    (!format || item.format === format) && (!selectInstrument || item.instrument)
    && (!kind || item.instrument === (kind === 'instrument'))
    && `${item.name} ${item.vendor}`.toLowerCase().includes(needle));
  const progress = catalog?.running
    ? (catalog.total ? `Scanning ${catalog.completed} of ${catalog.total}` : 'Finding installed plugins…')
    : catalog ? `${catalog.items.length} plugins${catalog.cached ? ' · Cached' : ''}` : 'Opening plugin browser…';

  return <main className="plugin-browser">
    <header>
      <button onClick={close}>{selectInstrument ? 'Back to MIDI Project' : 'Back to Arranger'}</button>
      <h2>{selectBuiltIn ? 'Create Instrument Track' : selectInstrument ? 'Instrument Browser' : 'Plugin Browser'}</h2>
      <button disabled={!catalog || catalog.running} onClick={() => void scan()}>{catalog?.cached ? 'Rescan' : 'Scan plugins'}</button>
    </header>
    <div className="plugin-filters">
      <input type="search" aria-label="Search plugins" placeholder="Search name or vendor" value={search}
        onChange={event => setSearch(event.target.value)} />
      <select aria-label="Plugin format" value={format} onChange={event => setFormat(event.target.value)}>
        <option value="">All formats</option><option>VST3</option><option>AU</option>
      </select>
      {!selectInstrument && <select aria-label="Plugin type" value={kind} onChange={event => setKind(event.target.value)}>
        <option value="">All types</option><option value="instrument">Instruments</option><option value="effect">Effects</option>
      </select>}
    </div>
    {selectBuiltIn && !format && <div className="plugin-filters" aria-label="Built-in instruments" role="group">
      {(['bass', 'drums'] as const).filter(item => item.includes(needle)).map(item =>
        <button key={item} onClick={() => selectBuiltIn(item)}>{item === 'bass' ? 'Built-in Bass' : 'Built-in Drums'}</button>)}
    </div>}
    <p role="status" title={catalog?.candidate}>{progress}</p>
    {(error || catalog?.cacheError) && <p role="alert">{error || catalog?.cacheError}</p>}
    {!!catalog?.failures.length && <details>
      <summary>{catalog.failures.length} scan failures</summary>
      <ul>{catalog.failures.map((failure, index) => <li key={index}>
        {failure.format} {failure.candidate} · {failure.error}</li>)}</ul>
    </details>}
    {visible.length ? <table>
      <thead><tr><th scope="col">Name</th><th scope="col">Vendor</th><th scope="col">Format</th><th scope="col">Type</th></tr></thead>
      <tbody>{visible.map(item => <tr key={`${item.format}:${item.id}`} title={item.location}>
        <td>{selectInstrument ? <button onClick={() => selectInstrument(item)}>{item.name}</button> : item.name}</td><td>{item.vendor || 'Unknown'}</td><td>{item.format}</td>
        <td>{item.instrument ? 'Instrument' : 'Effect'}</td>
      </tr>)}</tbody>
    </table> : catalog && !catalog.running && <p>{catalog.items.length ? 'No plugins match the filters.' : 'No plugins in the catalogue.'}</p>}
  </main>;
}
