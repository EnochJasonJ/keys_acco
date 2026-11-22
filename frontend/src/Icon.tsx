import type { ReactNode } from 'react';

const paths = {
  pointer: <path d="M6 3l12 9-6 1-3 6z" />,
  pencil: <path d="m5 15 11-11 4 4-11 11-5 1zm9-9 4 4" />,
  play: <path d="m6 4 13 8-13 8z" fill="currentColor" stroke="none" />,
  stop: <rect x="6" y="6" width="12" height="12" rx="1" fill="currentColor" stroke="none" />,
  record: <circle cx="12" cy="12" r="6" fill="currentColor" stroke="none" />,
  minus: <path d="M6 12h12" />,
  plus: <path d="M6 12h12m-6-6v12" />,
  folder: <path d="M3 7h7l2 2h9v10H3z" />,
  save: <path d="M4 4h13l3 3v13H4zm4 0v6h7V4m-7 16v-6h8v6" />,
  inspector: <><rect x="4" y="5" width="16" height="14" rx="1"/><path d="M9 5v14" /></>,
  piano: <><rect x="3" y="5" width="18" height="14" rx="1"/><path d="M8 5v8m4-8v8m4-8v8" /></>,
  zoomIn: <><circle cx="10" cy="10" r="5"/><path d="m14 14 5 5m-12-9h6m-3-3v6" /></>,
  zoomOut: <><circle cx="10" cy="10" r="5"/><path d="m14 14 5 5m-12-9h6" /></>,
  drums: <><ellipse cx="12" cy="8" rx="8" ry="4"/><path d="M4 8v7c0 2 3 4 8 4s8-2 8-4V8m-12 4v4m8-4v4" /></>,
  bass: <><path d="m13 11 6-7 2 2-7 7m-1-2c-2-2-4-2-5 0 0 1-1 2-3 2-4 0-4 7 1 7 3 0 5-2 5-4 0-1 1-2 3-3z"/><circle cx="8" cy="16" r="1" /></>,
  up: <path d="m6 15 6-6 6 6" />,
  down: <path d="m6 9 6 6 6-6" />,
} satisfies Record<string, ReactNode>;

export function Icon({ name }: { name: keyof typeof paths }) {
  return <svg className="ui-icon" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.65"
    strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">{paths[name]}</svg>;
}
