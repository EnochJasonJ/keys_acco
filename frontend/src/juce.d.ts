declare module '@juce-native' {
  export function getNativeFunction(name: string): (...args: unknown[]) => Promise<unknown>;
}

interface Window {
  __JUCE__?: {
    backend: {
      addEventListener(name: string, listener: (payload: unknown) => void): [string, number];
      removeEventListener(token: [string, number]): void;
    };
  };
}
