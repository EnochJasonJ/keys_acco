# Keys Arrange design system

Keys is a desktop workspace for recording a style and playing it live. The timeline leads. Its ruler, section markers, tracks, and piano roll share a time axis.

Use neutral graphite for the work surface and control groups, with hairline separators. Use cool blue for position and selection, steel blue for Drums, and violet for Bass. A warm playhead stays visible across both tracks. Red is for recording, teal is for active playback, and amber signals a pending section. Do not use track colors to represent transport state.

Use the macOS system sans for labels and compact controls. Use monospaced, tabular digits for the LCD only. Use the existing SVG icon set for icon-only actions, with accessible names and visible keyboard focus.

Keep bar selection and section assignment in the inspector, and retain them when it is collapsed. Clicking a marker selects its real assigned range. Put Play/Stop, Record, tempo, and bar/beat state in one transport group. Keep MIDI Setup in its existing native workspace.

Use real starter hits and recorded notes in regions. Preserve note time, pitch, duration, and velocity in the Canvas previews. Size the canvases to the visible viewport at up to twice its pixel density. Redraw notes on data, pitch, zoom, or scroll changes. Let existing bridge events drive the separate playhead.
