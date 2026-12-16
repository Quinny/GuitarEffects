function postAction(url) {
  return fetch(url, { method: 'POST' }).catch((err) => {
    console.error('Request failed:', url, err);
  });
}

function fetchJson(url) {
  return fetch(url).then((res) => {
    if (!res.ok) {
      throw new Error('HTTP ' + res.status);
    }
    return res.json();
  });
}

function copyTextToClipboard(text) {
  if (navigator.clipboard && window.isSecureContext) {
    return navigator.clipboard.writeText(text);
  }
  return new Promise((resolve, reject) => {
    try {
      const textarea = document.createElement('textarea');
      textarea.value = text;
      textarea.setAttribute('readonly', '');
      textarea.style.position = 'fixed';
      textarea.style.top = '-9999px';
      textarea.style.opacity = '0';
      document.body.appendChild(textarea);
      textarea.select();
      const ok = document.execCommand('copy');
      document.body.removeChild(textarea);
      if (ok) {
        resolve();
      } else {
        reject(new Error('Copy command failed'));
      }
    } catch (err) {
      reject(err);
    }
  });
}

// Header button & popover showing an offline QR code and LAN URLs for phones.
class ConnectPhoneControl extends React.Component {
  constructor(props) {
    super(props);
    this.state = {
      info: null,
      open: false,
      copiedKey: ''
    };
    this.wrapperRef = null;
    this.copyTimer = null;
    this.isMountedFlag = false;
    this.setWrapperRef = this.setWrapperRef.bind(this);
    this.toggleOpen = this.toggleOpen.bind(this);
    this.closePopover = this.closePopover.bind(this);
    this.handleOutsideClick = this.handleOutsideClick.bind(this);
    this.handleKeyDown = this.handleKeyDown.bind(this);
  }

  componentDidMount() {
    this.isMountedFlag = true;
    document.addEventListener('mousedown', this.handleOutsideClick);
    document.addEventListener('keydown', this.handleKeyDown);
    fetchJson('/api/network-info')
      .then((data) => {
        if (this.isMountedFlag) {
          this.setState({ info: data });
        }
      })
      .catch((err) => console.error('Failed to load network info:', err));
  }

  componentWillUnmount() {
    this.isMountedFlag = false;
    document.removeEventListener('mousedown', this.handleOutsideClick);
    document.removeEventListener('keydown', this.handleKeyDown);
    if (this.copyTimer) {
      clearTimeout(this.copyTimer);
      this.copyTimer = null;
    }
  }

  setWrapperRef(el) {
    this.wrapperRef = el;
  }

  toggleOpen() {
    this.setState((prev) => ({ open: !prev.open }));
  }

  closePopover() {
    if (this.state.open) {
      this.setState({ open: false });
    }
  }

  handleOutsideClick(event) {
    if (
      this.state.open &&
      this.wrapperRef &&
      !this.wrapperRef.contains(event.target)
    ) {
      this.setState({ open: false });
    }
  }

  handleKeyDown(event) {
    if (this.state.open && event.key === 'Escape') {
      this.setState({ open: false });
    }
  }

  copyUrl(key, value) {
    if (!value) {
      return;
    }
    copyTextToClipboard(value)
      .then(() => {
        if (!this.isMountedFlag) {
          return;
        }
        if (this.copyTimer) {
          clearTimeout(this.copyTimer);
        }
        this.setState({ copiedKey: key });
        this.copyTimer = setTimeout(() => {
          if (this.isMountedFlag) {
            this.setState({ copiedKey: '' });
          }
        }, 1500);
      })
      .catch((err) => console.error('Copy failed:', err));
  }

  renderUrlRow(label, key, urlValue) {
    if (!urlValue) {
      return null;
    }
    const copied = this.state.copiedKey === key;
    return (
      <div className="mt-2">
        <div className="small text-muted mb-1">{label}</div>
        <div className="connect-phone-url-row">
          <a
            href={urlValue}
            target="_blank"
            rel="noopener noreferrer"
            className="connect-phone-url-link text-info"
            title={urlValue}>
            {urlValue}
          </a>
          <button
            type="button"
            className={
              'btn btn-sm py-0 px-2 ' +
              (copied ? 'btn-success' : 'btn-outline-light')
            }
            onClick={() => this.copyUrl(key, urlValue)}>
            {copied ? 'Copied' : 'Copy'}
          </button>
        </div>
      </div>
    );
  }

  render() {
    const info = this.state.info;
    const qr =
      this.state.open &&
      info &&
      info.url &&
      window.QrCode &&
      typeof window.QrCode.encode === 'function'
        ? window.QrCode.encode(info.url, 4)
        : null;

    return (
      <div className="connect-phone-wrapper ml-2 mb-1" ref={this.setWrapperRef}>
        <button
          type="button"
          className={
            'btn btn-sm connect-phone-btn ' +
            (this.state.open ? 'btn-success' : 'btn-outline-success')
          }
          onClick={this.toggleOpen}
          title="Scan QR code to open Pedal Board on your phone">
          <svg
            width="14"
            height="14"
            viewBox="0 0 16 16"
            fill="currentColor"
            aria-hidden="true">
            <path d="M1 1h6v6H1V1zm1.5 1.5v3h3v-3h-3zM9 1h6v6H9V1zm1.5 1.5v3h3v-3h-3zM1 9h6v6H1V9zm1.5 1.5v3h3v-3h-3zM9 9h2v2H9V9zm2 2h2v2h-2v-2zm2-2h2v2h-2V9zm-4 4h2v2H9v-2zm4 0h2v2h-2v-2z" />
          </svg>
          <span>Connect Phone</span>
        </button>

        {this.state.open && (
          <div
            className="card connect-phone-popover"
            role="dialog"
            aria-label="Connect Phone">
            <div className="card-body p-3">
              <div className="d-flex justify-content-between align-items-center mb-1">
                <strong className="mb-0">Connect Phone</strong>
                <button
                  type="button"
                  className="close text-light"
                  aria-label="Close"
                  onClick={this.closePopover}>
                  <span aria-hidden="true">&times;</span>
                </button>
              </div>
              <div className="small text-muted mb-2">
                Scan on the same Wi-Fi network:
              </div>

              {info ? (
                <div>
                  {qr && (
                    <div className="my-2">
                      <svg
                        className="connect-phone-qr"
                        viewBox={'0 0 ' + qr.viewSize + ' ' + qr.viewSize}
                        width="196"
                        height="196"
                        shapeRendering="crispEdges"
                        role="img"
                        aria-label={'QR code for ' + info.url}>
                        <rect width="100%" height="100%" fill="#ffffff" />
                        <path d={qr.pathData} fill="#000000" />
                      </svg>
                    </div>
                  )}
                  {this.renderUrlRow('IP Address', 'ip', info.url)}
                  {this.renderUrlRow('Local Hostname (.local)', 'mdns', info.mdnsUrl)}
                </div>
              ) : (
                <div className="small text-muted py-2 text-center">
                  Loading network info...
                </div>
              )}
            </div>
          </div>
        )}
      </div>
    );
  }
}

// A pedal which is available to be added as an active pedal.
class AvailablePedal extends React.Component {
  constructor(props) {
    super(props);
    this.add = this.add.bind(this);
  }

  // Add this pedal to the active pedal list.
  add() {
    postAction('/add_pedal/' + encodeURIComponent(this.props.name));
  }

  render() {
    return (
      <button className="btn btn-primary btn-sm" onClick={this.add}>
        {this.props.name}
      </button>
    );
  }
}

// The list of pedals available to be added to the board.
class AvailablePedalList extends React.Component {
  constructor(props) {
    super(props);
    this.state = {
      pedals: [],
      temp: 0
    };
    this.queryTemp = this.queryTemp.bind(this);
    this.tempTimer = null;
    this.isMountedFlag = false;
  }

  // Fetch the list of available pedals from the server.
  componentDidMount() {
    this.isMountedFlag = true;
    fetchJson('/available_pedals')
      .then((pedals) => {
        if (this.isMountedFlag) {
          this.setState({ pedals: pedals.slice().sort() });
        }
      })
      .catch((err) => console.error(err));

    this.queryTemp();
    this.tempTimer = setInterval(this.queryTemp, 10000);
  }

  componentWillUnmount() {
    this.isMountedFlag = false;
    if (this.tempTimer) {
      clearInterval(this.tempTimer);
      this.tempTimer = null;
    }
  }

  // Query the core temperature of the device.
  queryTemp() {
    fetchJson('/temp')
      .then((response) => {
        if (this.isMountedFlag) {
          this.setState({ temp: response.temp });
        }
      })
      .catch((err) => console.error(err));
  }

  render() {
    const availablePedals = this.state.pedals.map((pedal) => (
      <AvailablePedal key={pedal} name={pedal} />
    ));

    return (
      <div className="available-pedal-list" align="center">
        {availablePedals}
        <button className="btn btn-secondary btn-sm" type="button">
          {this.state.temp} °C
        </button>
      </div>
    );
  }
}

// A knob which adjusts the settings of an active pedal.
class Knob extends React.Component {
  constructor(props) {
    super(props);
    this.state = {
      draftValue: String(props.value),
      isEditing: false
    };
    this.debounceTimer = null;
    this.onChange = this.onChange.bind(this);
    this.onFocus = this.onFocus.bind(this);
    this.onBlur = this.onBlur.bind(this);
    this.onKeyDown = this.onKeyDown.bind(this);
  }

  componentWillReceiveProps(nextProps) {
    if (!this.state.isEditing && nextProps.value !== this.props.value) {
      this.setState({ draftValue: String(nextProps.value) });
    }
  }

  componentWillUnmount() {
    if (this.debounceTimer) {
      clearTimeout(this.debounceTimer);
    }
  }

  sendKnobUpdate(numericValue) {
    if (!Number.isFinite(numericValue)) {
      return;
    }
    const params = new URLSearchParams({
      name: this.props.name,
      value: String(numericValue)
    });
    postAction('/adjust_knob/' + this.props.pedalIndex + '?' + params.toString());
  }

  tweak(sign) {
    const next = Number(
      (this.props.value + sign * this.props.tweakAmount).toFixed(4)
    );
    this.setState({ draftValue: String(next) });
    this.sendKnobUpdate(next);
  }

  onFocus() {
    this.setState({
      isEditing: true,
      draftValue: String(this.props.value)
    });
  }

  onBlur() {
    if (this.debounceTimer) {
      clearTimeout(this.debounceTimer);
      this.debounceTimer = null;
    }
    const parsed = parseFloat(this.state.draftValue);
    if (Number.isFinite(parsed)) {
      this.sendKnobUpdate(parsed);
      this.setState({ isEditing: false, draftValue: String(parsed) });
    } else {
      this.setState({
        isEditing: false,
        draftValue: String(this.props.value)
      });
    }
  }

  onKeyDown(event) {
    if (event.key === 'Enter') {
      event.target.blur();
    }
  }

  // Debounce valid numeric updates while allowing intermediate edits like "0.".
  onChange(event) {
    const raw = event.target.value;
    this.setState({ draftValue: raw });

    if (this.debounceTimer) {
      clearTimeout(this.debounceTimer);
    }
    const trimmed = raw.trim();
    if (trimmed !== '' && !trimmed.endsWith('.')) {
      const parsed = Number(trimmed);
      if (Number.isFinite(parsed)) {
        this.debounceTimer = setTimeout(() => {
          this.sendKnobUpdate(parsed);
        }, 150);
      }
    }
  }

  render() {
    const displayValue = this.state.isEditing
      ? this.state.draftValue
      : this.props.value;

    return (
      <div className="knob">
        {this.props.name}
        <button
          className="btn btn-primary btn-sm"
          type="button"
          onClick={this.tweak.bind(this, -1)}>
          -
        </button>
        <input
          value={displayValue}
          onFocus={this.onFocus}
          onBlur={this.onBlur}
          onKeyDown={this.onKeyDown}
          onChange={this.onChange}
        />
        <button
          className="btn btn-primary btn-sm"
          type="button"
          onClick={this.tweak.bind(this, 1)}>
          +
        </button>
      </div>
    );
  }
}

// An active pedal which is running on the board and applying effects to the
// signal.
class ActivePedal extends React.Component {
  constructor(props) {
    super(props);
    this.remove = this.remove.bind(this);
    this.push = this.push.bind(this);
  }

  // Remove this pedal from the board.
  remove() {
    postAction('/remove_pedal/' + this.props.index);
  }

  // Push the button on this pedal.
  push() {
    postAction('/push_button/' + this.props.index);
  }

  render() {
    const knobs = this.props.knobs.map((knob) => (
      <Knob
        key={knob.name}
        name={knob.name}
        value={knob.value}
        tweakAmount={knob.tweak_amount}
        pedalIndex={this.props.index}
      />
    ));

    return (
      <div className="active-pedal">
        <h4 className="card-title">
          {this.props.name}
          {this.props.summary && (
            <span className="h6 d-inline-block card-subtitle text-muted float-right margin-top">
              #{this.props.index}
            </span>
          )}
        </h4>

        {!this.props.summary && knobs}
        <br />
        <button
          className="btn btn-sm btn-secondary"
          type="button"
          onClick={this.push}>
          {this.props.state}
        </button>
        &nbsp;
        <button
          className="btn btn-danger btn-sm"
          type="button"
          onClick={this.remove}>
          Remove
        </button>
      </div>
    );
  }
}

// Audio input/output device selector bar (including pre-recorded demo riff).
class DeviceSelector extends React.Component {
  constructor(props) {
    super(props);
    this.state = {
      inputs: [],
      outputs: [],
      selectedInput: -1,
      selectedOutput: 0,
      sampleRate: 0,
      switching: false,
      error: ''
    };
    this.isMountedFlag = false;
    this.refreshDevices = this.refreshDevices.bind(this);
    this.onInputChange = this.onInputChange.bind(this);
    this.onOutputChange = this.onOutputChange.bind(this);
  }

  componentDidMount() {
    this.isMountedFlag = true;
    this.refreshDevices();
  }

  componentWillReceiveProps(nextProps) {
    if (nextProps.refreshToken !== this.props.refreshToken) {
      this.refreshDevices();
    }
  }

  componentWillUnmount() {
    this.isMountedFlag = false;
  }

  refreshDevices() {
    fetchJson('/devices')
      .then((data) => {
        if (!this.isMountedFlag) {
          return;
        }
        this.setState({
          inputs: data.inputs || [],
          outputs: data.outputs || [],
          selectedInput: data.selected_input,
          selectedOutput: data.selected_output,
          sampleRate: data.sample_rate || 0
        });
      })
      .catch((err) => console.error(err));
  }

  applySelection(inputId, outputId) {
    this.setState({
      selectedInput: inputId,
      selectedOutput: outputId,
      switching: true,
      error: ''
    });
    const params = new URLSearchParams({
      input: String(inputId),
      output: String(outputId)
    });
    fetch('/select_devices?' + params.toString(), { method: 'POST' })
      .then((res) => {
        if (!res.ok) {
          return res.text().then((msg) => {
            throw new Error(msg || 'HTTP ' + res.status);
          });
        }
        if (this.isMountedFlag) {
          this.setState({ switching: false, error: '' });
          this.refreshDevices();
        }
      })
      .catch((err) => {
        if (this.isMountedFlag) {
          this.setState({
            switching: false,
            error: err.message || 'Failed to switch device'
          });
          this.refreshDevices();
        }
      });
  }

  onInputChange(event) {
    const newInput = parseInt(event.target.value, 10);
    this.applySelection(newInput, this.state.selectedOutput);
  }

  onOutputChange(event) {
    const newOutput = parseInt(event.target.value, 10);
    this.applySelection(this.state.selectedInput, newOutput);
  }

  render() {
    const inputOptions = this.state.inputs.map((dev) => (
      <option key={'in-' + dev.id} value={dev.id}>
        {dev.name}
      </option>
    ));
    const outputOptions = this.state.outputs.map((dev) => (
      <option key={'out-' + dev.id} value={dev.id}>
        {dev.name}
      </option>
    ));

    return (
      <div className="device-selector mb-3">
        <div className="form-inline justify-content-center">
          <label className="mr-2 font-weight-bold" htmlFor="audio-input-select">
            Input:
          </label>
          <select
            id="audio-input-select"
            className="form-control form-control-sm mr-3 mb-1"
            value={this.state.selectedInput}
            disabled={this.state.switching}
            onChange={this.onInputChange}>
            {inputOptions}
          </select>

          <label className="mr-2 font-weight-bold" htmlFor="audio-output-select">
            Output:
          </label>
          <select
            id="audio-output-select"
            className="form-control form-control-sm mr-2 mb-1"
            value={this.state.selectedOutput}
            disabled={this.state.switching}
            onChange={this.onOutputChange}>
            {outputOptions}
          </select>

          <button
            type="button"
            className="btn btn-outline-secondary btn-sm mb-1"
            disabled={this.state.switching}
            onClick={this.refreshDevices}
            title="Re-scan connected audio interfaces">
            Rescan
          </button>

          {this.state.sampleRate > 0 && (
            <span className="badge badge-dark ml-2 mb-1">
              {this.state.sampleRate} Hz
            </span>
          )}

          <ConnectPhoneControl />
        </div>
        {this.state.error && (
          <div className="text-danger text-center small mt-1">
            {this.state.error}
          </div>
        )}
      </div>
    );
  }
}

// The board of active pedals.
class PedalBoard extends React.Component {
  constructor(props) {
    super(props);
    this.state = {
      pedals: []
    };
    this.isMountedFlag = false;
    this.refresh = this.refresh.bind(this);
  }

  componentDidMount() {
    this.isMountedFlag = true;
    this.refresh();
  }

  componentWillReceiveProps(nextProps) {
    if (nextProps.refreshToken !== this.props.refreshToken) {
      this.refresh();
    }
  }

  componentWillUnmount() {
    this.isMountedFlag = false;
  }

  // Refetch the active pedals from the server.
  refresh() {
    fetchJson('/active_pedals')
      .then((response) => {
        if (this.isMountedFlag) {
          this.setState({ pedals: response.pedals || [] });
        }
      })
      .catch((err) => console.error(err));
  }

  render() {
    const fullView = this.state.pedals.map((pedal, index) => (
      <div className="row mb-3" key={'full-' + index + '-' + pedal.name}>
        <div className="col-md-8 offset-md-2 col-12">
          <div className="card">
            <div className="card-body">
              <ActivePedal
                name={pedal.name}
                state={pedal.state}
                knobs={pedal.knobs}
                index={index}
                summary={false}
              />
            </div>
          </div>
        </div>
      </div>
    ));

    const summaryView = this.state.pedals.map((pedal, index) => (
      <div className="col-auto mb-3" key={'summary-' + index + '-' + pedal.name}>
        <div className="card">
          <div className="card-body">
            <ActivePedal
              name={pedal.name}
              state={pedal.state}
              knobs={pedal.knobs}
              index={index}
              summary={true}
            />
          </div>
        </div>
      </div>
    ));

    return (
      <div>
        <div className="row justify-content-md-center">{summaryView}</div>
        {fullView}
      </div>
    );
  }
}

// Collapsible HTML5 Canvas oscilloscope connected to `/ws/signal`.
// Connects and subscribes ONLY when expanded and `document.visibilityState === "visible"`.
class SignalVisualizer extends React.Component {
  constructor(props) {
    super(props);
    this.state = {
      open: false,
      connected: false
    };
    this.ringSize = 2048;
    this.displaySize = 1024;
    this.ring = new Float32Array(this.ringSize);
    this.writePos = 0;
    this.dirty = true;
    this.socket = null;
    this.subscribed = false;
    this.rafId = null;
    this.reconnectTimer = null;
    this.reconnectDelayMs = 500;
    this.canvas = null;
    this.isMountedFlag = false;

    this.toggleOpen = this.toggleOpen.bind(this);
    this.onVisibilityChange = this.onVisibilityChange.bind(this);
    this.renderFrame = this.renderFrame.bind(this);
    this.setCanvasRef = this.setCanvasRef.bind(this);
  }

  componentDidMount() {
    this.isMountedFlag = true;
    document.addEventListener('visibilitychange', this.onVisibilityChange);
    this.syncStreamState();
  }

  componentDidUpdate() {
    this.syncStreamState();
  }

  componentWillUnmount() {
    this.isMountedFlag = false;
    document.removeEventListener('visibilitychange', this.onVisibilityChange);
    this.stopAnimation();
    if (this.reconnectTimer) {
      clearTimeout(this.reconnectTimer);
      this.reconnectTimer = null;
    }
    if (this.socket) {
      if (this.socket.readyState === WebSocket.OPEN && this.subscribed) {
        try {
          this.socket.send(JSON.stringify({ action: 'unsubscribe' }));
        } catch (e) {}
      }
      this.subscribed = false;
      this.socket.onclose = null;
      this.socket.onmessage = null;
      this.socket.close();
      this.socket = null;
    }
  }

  isEffectiveVisible() {
    return (
      this.isMountedFlag &&
      this.state.open &&
      document.visibilityState === 'visible'
    );
  }

  toggleOpen() {
    this.setState((prev) => ({ open: !prev.open }));
  }

  onVisibilityChange() {
    this.syncStreamState();
  }

  setCanvasRef(el) {
    this.canvas = el;
    if (el) {
      this.dirty = true;
    }
  }

  ensureSocket() {
    if (
      this.socket &&
      (this.socket.readyState === WebSocket.OPEN ||
        this.socket.readyState === WebSocket.CONNECTING)
    ) {
      return;
    }

    const proto = window.location.protocol === 'https:' ? 'wss://' : 'ws://';
    const sock = new WebSocket(proto + window.location.host + '/ws/signal');
    sock.binaryType = 'arraybuffer';
    this.socket = sock;

    sock.onopen = () => {
      this.reconnectDelayMs = 500;
      if (this.isMountedFlag) {
        this.setState({ connected: true });
      }
      if (this.isEffectiveVisible()) {
        this.sendSubscribe();
      }
    };

    sock.onmessage = (event) => {
      if (
        !this.isEffectiveVisible() ||
        !(event.data instanceof ArrayBuffer) ||
        event.data.byteLength < 4
      ) {
        return;
      }
      const incoming = new Float32Array(event.data);
      const n = incoming.length;
      if (n >= this.ringSize) {
        this.ring.set(incoming.subarray(n - this.ringSize));
        this.writePos = 0;
      } else {
        const firstChunk = Math.min(n, this.ringSize - this.writePos);
        this.ring.set(incoming.subarray(0, firstChunk), this.writePos);
        if (n > firstChunk) {
          this.ring.set(incoming.subarray(firstChunk), 0);
        }
        this.writePos = (this.writePos + n) % this.ringSize;
      }
      this.dirty = true;
    };

    sock.onclose = () => {
      this.subscribed = false;
      this.socket = null;
      if (this.isMountedFlag) {
        this.setState({ connected: false });
      }
      if (this.isEffectiveVisible()) {
        const delay = this.reconnectDelayMs;
        this.reconnectDelayMs = Math.min(this.reconnectDelayMs * 2, 5000);
        this.reconnectTimer = setTimeout(() => {
          this.reconnectTimer = null;
          this.syncStreamState();
        }, delay);
      }
    };

    sock.onerror = () => {
      sock.close();
    };
  }

  sendSubscribe() {
    if (
      this.socket &&
      this.socket.readyState === WebSocket.OPEN &&
      !this.subscribed
    ) {
      this.socket.send(JSON.stringify({ action: 'subscribe' }));
      this.subscribed = true;
      this.dirty = true;
    }
  }

  sendUnsubscribe() {
    if (
      this.socket &&
      this.socket.readyState === WebSocket.OPEN &&
      this.subscribed
    ) {
      try {
        this.socket.send(JSON.stringify({ action: 'unsubscribe' }));
      } catch (e) {}
    }
    this.subscribed = false;
  }

  startAnimation() {
    if (this.rafId === null) {
      this.dirty = true;
      this.rafId = window.requestAnimationFrame(this.renderFrame);
    }
  }

  stopAnimation() {
    if (this.rafId !== null) {
      window.cancelAnimationFrame(this.rafId);
      this.rafId = null;
    }
  }

  syncStreamState() {
    if (this.isEffectiveVisible()) {
      this.ensureSocket();
      this.sendSubscribe();
      this.startAnimation();
    } else {
      this.stopAnimation();
      if (this.reconnectTimer) {
        clearTimeout(this.reconnectTimer);
        this.reconnectTimer = null;
      }
      this.sendUnsubscribe();
    }
  }

  renderFrame() {
    if (!this.isEffectiveVisible()) {
      this.rafId = null;
      return;
    }
    if (this.dirty && this.canvas) {
      this.drawWaveform();
      this.dirty = false;
    }
    this.rafId = window.requestAnimationFrame(this.renderFrame);
  }

  drawWaveform() {
    const canvas = this.canvas;
    const dpr = window.devicePixelRatio || 1;
    const cssWidth = canvas.clientWidth || 640;
    const cssHeight = canvas.clientHeight || 160;
    const targetW = Math.floor(cssWidth * dpr);
    const targetH = Math.floor(cssHeight * dpr);
    if (canvas.width !== targetW || canvas.height !== targetH) {
      canvas.width = targetW;
      canvas.height = targetH;
    }

    const ctx = canvas.getContext('2d');
    const w = canvas.width;
    const h = canvas.height;
    const midY = h * 0.5;

    ctx.fillStyle = '#11161d';
    ctx.fillRect(0, 0, w, h);

    // Subtle reference grid lines at 0 and +/- 0.5 amplitude.
    ctx.strokeStyle = '#26303d';
    ctx.lineWidth = Math.max(1, dpr);
    ctx.beginPath();
    ctx.moveTo(0, midY);
    ctx.lineTo(w, midY);
    ctx.moveTo(0, h * 0.25);
    ctx.lineTo(w, h * 0.25);
    ctx.moveTo(0, h * 0.75);
    ctx.lineTo(w, h * 0.75);
    ctx.stroke();

    // Find a rising-edge zero-crossing trigger in the older half of the ring
    // buffer so periodic guitar waveforms appear steady on screen.
    const ringSize = this.ringSize;
    const displayLen = this.displaySize;
    const searchStart = this.writePos;
    let triggerOffset = ringSize - displayLen;
    for (let i = 1; i < ringSize - displayLen; ++i) {
      const prev = this.ring[(searchStart + i - 1) % ringSize];
      const curr = this.ring[(searchStart + i) % ringSize];
      if (prev <= 0.0 && curr > 0.0) {
        triggerOffset = i;
        break;
      }
    }

    ctx.strokeStyle = '#00bc8c';
    ctx.lineWidth = Math.max(1.5, 1.5 * dpr);
    ctx.beginPath();
    const scaleX = w / (displayLen - 1);
    const scaleY = h * 0.45;
    for (let i = 0; i < displayLen; ++i) {
      const sample = this.ring[(searchStart + triggerOffset + i) % ringSize];
      const x = i * scaleX;
      const y = midY - sample * scaleY;
      if (i === 0) {
        ctx.moveTo(x, y);
      } else {
        ctx.lineTo(x, y);
      }
    }
    ctx.stroke();
  }

  render() {
    return (
      <div className="signal-visualizer mb-3">
        <div className="text-center mb-2">
          <button
            type="button"
            className="btn btn-outline-info btn-sm"
            onClick={this.toggleOpen}>
            {this.state.open
              ? 'Hide Signal Visualizer'
              : 'Show Signal Visualizer'}
          </button>
        </div>
        {this.state.open && (
          <div className="row">
            <div className="col-md-8 offset-md-2 col-12">
              <div className="card">
                <div className="card-body p-2">
                  <canvas
                    ref={this.setCanvasRef}
                    className="signal-canvas"
                  />
                </div>
              </div>
            </div>
          </div>
        )}
      </div>
    );
  }
}

class App extends React.Component {
  constructor(props) {
    super(props);
    this.state = {
      refreshToken: 0
    };
    this.socket = null;
    this.reconnectTimer = null;
    this.reconnectDelayMs = 500;
    this.isMountedFlag = false;
    this.connectWebSocket = this.connectWebSocket.bind(this);
  }

  componentDidMount() {
    this.isMountedFlag = true;
    this.connectWebSocket();
  }

  componentWillUnmount() {
    this.isMountedFlag = false;
    if (this.reconnectTimer) {
      clearTimeout(this.reconnectTimer);
      this.reconnectTimer = null;
    }
    if (this.socket) {
      this.socket.onclose = null;
      this.socket.close();
      this.socket = null;
    }
  }

  connectWebSocket() {
    if (!this.isMountedFlag) {
      return;
    }
    const proto = window.location.protocol === 'https:' ? 'wss://' : 'ws://';
    const sock = new WebSocket(proto + window.location.host + '/updates');
    this.socket = sock;

    sock.onopen = () => {
      this.reconnectDelayMs = 500;
    };
    sock.onmessage = () => {
      if (this.isMountedFlag) {
        this.setState((prev) => ({ refreshToken: prev.refreshToken + 1 }));
      }
    };
    sock.onclose = () => {
      if (!this.isMountedFlag) {
        return;
      }
      const delay = this.reconnectDelayMs;
      this.reconnectDelayMs = Math.min(this.reconnectDelayMs * 2, 5000);
      this.reconnectTimer = setTimeout(this.connectWebSocket, delay);
    };
    sock.onerror = () => {
      sock.close();
    };
  }

  render() {
    return (
      <div>
        <DeviceSelector refreshToken={this.state.refreshToken} />
        <SignalVisualizer />
        <AvailablePedalList />
        <hr />
        <PedalBoard refreshToken={this.state.refreshToken} />
      </div>
    );
  }
}

function mountApp() {
  ReactDOM.render(<App />, document.getElementById('pedalboard'));
}

if (document.readyState === 'loading') {
  document.addEventListener('DOMContentLoaded', mountApp);
} else {
  mountApp();
}

