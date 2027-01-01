#!/usr/bin/env node
// A second Bingo client for private test rooms. No game or npm packages required.
import { spawnSync } from 'node:child_process'
import { randomUUID } from 'node:crypto'
import { lookup } from 'node:dns/promises'
import { readFileSync } from 'node:fs'
import { homedir } from 'node:os'
import { join } from 'node:path'
import { createInterface } from 'node:readline/promises'
import { Writable } from 'node:stream'
import { parseArgs } from 'node:util'

const { values: opts } = parseArgs({ options: {
  manual: { type: 'boolean' }, seconds: { type: 'string', default: '20' },
  name: { type: 'string', default: 'Player 2' }, help: { type: 'boolean' },
} })
const help = 'board  ·  step  ·  take 7  ·  undo 7  ·  pause  ·  auto 5  ·  rematch  ·  quit'
if (opts.help) {
  console.log('player2.mjs [--manual] [--seconds 20] [--name "Player 2"]')
  console.log('Create a multiplayer room in RLOverlay, join here, then start in the plugin.')
  console.log(help)
  process.exit(0)
}
function fail(message) {
  console.error(message)
  process.exit(1)
}
if (!globalThis.WebSocket) {
  // Node 20 ships the client behind a flag, even when invoked via the shebang.
  const flag = '--experimental-websocket'
  if (!process.allowedNodeEnvironmentFlags.has(flag) || process.execArgv.includes(flag))
    fail('Use a Node version with WebSocket support, such as Node 24.')
  const child = spawnSync(process.execPath, [flag, ...process.argv.slice(1)], { stdio: 'inherit' })
  process.exit(child.status ?? 1)
}
function validDelay(n) { return Number.isInteger(n) && n >= 1 && n <= 3600 }
let seconds = Number(opts.seconds)
if (!validDelay(seconds)) fail('Choose an interval of 1 to 3600 seconds.')

// Suppress readline echo for both secrets, including pasted text and edits.
let hidden = false
const output = new Writable({
  write(chunk, encoding, done) {
    if (!hidden) process.stdout.write(chunk)
    done()
  },
})
const interactive = !!process.stdin.isTTY
const cli = createInterface({ input: process.stdin, output, terminal: interactive, historySize: 0 })
cli.on('SIGINT', () => process.exit(0))
cli.on('close', () => process.exit(0))
async function secret(label) {
  hidden = true
  process.stdout.write(label + ' (hidden) > ')
  try { return await cli.question('') }
  finally { hidden = false; console.log() }
}
function serverUrl(address) {
  address = address.trim()
  if (!address.includes('://')) address = 'wss://' + address
  let url
  try { url = new URL(address) } catch { return }
  const local = ['localhost', '127.0.0.1', '[::1]'].includes(url.hostname)
  if (url.username || url.password || url.search || url.hash ||
      !(url.protocol === 'wss:' || (local && url.protocol === 'ws:'))) return
  if (url.pathname === '/') url.pathname = '/v1/ws'
  return url
}
function savedServer() {
  const config = process.platform === 'win32' ? process.env.APPDATA
    : process.env.XDG_CONFIG_HOME || join(homedir(), '.config')
  if (!config) return
  try {
    const ini = readFileSync(join(config, 'rloverlay', 'bingo.ini'), 'utf8')
    const address = ini.match(/^url=([^\r\n]+)$/m)?.[1]
    if (address) return serverUrl(address)
  } catch { /* No local RLOverlay profile. */ }
}
if (!interactive && (!process.env.BINGO_SERVER || !process.env.BINGO_ROOM))
  fail('Run node server/player2.mjs in an interactive terminal to enter your connection details.')
const invalid = interactive ? console.error : fail
const saved = interactive && savedServer()
const prompt = saved ? 'Server address (Enter for RLOverlay’s saved server) > '
  : 'Server address (bingo.example.com, wss:// by default) > '
let url, code
while (!url) {
  const address = interactive ? (await cli.question(prompt)).trim() : process.env.BINGO_SERVER
  const candidate = address ? serverUrl(address) : saved
  if (!candidate) {
    invalid('Enter a hostname like bingo.example.com. Use ws:// only for a local server.')
    continue
  }
  try {
    await lookup(candidate.hostname.replace(/^\[|\]$/g, ''))
    url = candidate
  } catch (error) {
    invalid('Cannot resolve the server hostname (' + error.code + '). Check the current address in Bingo.')
  }
}
const password = interactive ? await secret('Server password') : process.env.BINGO_PASSWORD ?? ''
while (true) {
  code = (interactive ? await secret('Room code') : process.env.BINGO_ROOM).trim().toUpperCase()
  if (/^[A-Z2-9]{6}$/.test(code)) break
  invalid('Copy the six-character room code from Bingo.')
}

let socket, session, state, pending, timer, deadline
let automatic = !opts.manual
let retries = 0
function me() { return state.players.find(p => p.id === session.id) }
function available(i) {
  return me().progress[i] < state.card[i].target && state.owners[i] == null
}
function board() {
  if (!state?.card.length) return console.log('Waiting for the host to start the game.')
  console.log('Squares 1–25, left to right from the top. * marks your manual claims.')
  state.card.forEach((tile, i) => {
    const progress = me().progress[i]
    const marker = me().claims.includes(i) ? '*' : state.owners[i] != null && state.owners[i] !== session.id ? 'x'
      : progress >= tile.target ? '+' : ' '
    console.log(String(i + 1).padStart(2), marker, tile.label, '(' + progress + '/' + tile.target + ')')
  })
}
function send(action, description) {
  if (!state || pending) return console.log('Waiting for the server.')
  pending = description
  socket.send(JSON.stringify({ ...action, seq: session.seq + 1 }))
  deadline = setTimeout(() => socket.close(), 12000)
}
function play(index, undo = false) {
  if (!state?.card.length || state.winner || pending) return console.log('Waiting for an active turn.')
  if (index === undefined) {
    const open = state.card.map((_, i) => i).filter(available)
    index = open[Math.floor(Math.random() * open.length)]
  }
  const tile = state.card[index]
  if (!tile || (undo ? !me().claims.includes(index) : !available(index)))
    return console.log('Square unavailable. Type board to see the card.')
  const label = '#' + (index + 1) + ' ' + tile.label
  if (tile.stat === 'manual')
    return send({ type: 'manual', index, checked: !undo }, (undo ? 'Undid ' : 'Claimed ') + label)

  // A fresh synthetic match keeps these totals independent of the real game.
  // A multi-win objective advances by one win per report.
  const win = tile.stat === 'wins' || tile.stat === 'otWins'
  const stats = win ? { won: true, overtime: tile.stat === 'otWins' }
    : { [tile.stat]: tile.singleMatch ? tile.target : tile.target - me().progress[index] }
  send({ type: 'stats', match: randomUUID(), stats }, 'Reported stats for ' + label)
}
function vote() {
  if (!state?.winner) return console.log('Finish this round first.')
  if (!state.rematchVotes.includes(session.id))
    send({ type: 'rematch', checked: true }, 'Voted for a rematch.')
}
function schedule() {
  clearTimeout(timer)
  if (!automatic || !state?.card.length || state.winner) return
  timer = setTimeout(() => {
    if (!pending && state.players.some(p => p.id !== session.id && p.connected)) play()
    schedule()
  }, seconds * 1000)
}
function update(next) {
  const previous = state
  state = next
  if (!previous) {
    console.log('Joined ' + state.mode + '. ' + (automatic ? 'Playing every ' + seconds + 's.' : 'Manual mode.'))
    console.log(help)
    if (!state.card.length) console.log('Click Start game in RLOverlay.')
  }
  if (state.card.length && previous?.round !== state.round) {
    console.log('Round ' + state.round + ' started.')
    board()
    schedule()
  }
  if (state.winner) {
    clearTimeout(timer)
    if (!previous?.winner) console.log('Winner — ' + state.winner + '. Choose Rematch in RLOverlay.')
    if (automatic && state.rematchVotes.some(id => id !== session.id)) vote()
  }
}
function connect() {
  socket = new WebSocket(url)
  deadline = setTimeout(() => socket.close(), 15000)
  socket.onopen = () => socket.send(JSON.stringify(session
    ? { type: 'resume', token: session.token, code, password }
    : { type: 'join', name: opts.name, code, password }))
  socket.onmessage = ({ data }) => {
    const msg = JSON.parse(data)
    if (msg.type === 'session') {
      session = msg
      retries = 0
      clearTimeout(deadline)
    } else if (msg.type === 'state') {
      update(msg)
    } else if (msg.type === 'ack') {
      clearTimeout(deadline)
      session.seq = msg.seq
      console.log(pending)
      pending = undefined
    } else if (msg.type === 'error') {
      clearTimeout(deadline)
      if (!state) fail('Could not enter room — ' + msg.error + '. Check the open room, password and name.')
      console.error('Move rejected — ' + msg.error)
      pending = undefined
    }
  }
  socket.onerror = event => {
    const reason = event.error?.cause?.code || event.message || 'Check the connection and /v1/ws endpoint.'
    if (!session) fail('WebSocket connection failed. ' + reason)
    console.error('WebSocket error. ' + reason)
  }
  socket.onclose = () => {
    clearTimeout(timer)
    clearTimeout(deadline)
    state = pending = undefined
    if (!session || retries >= 5) fail('Disconnected. Check the server and create a fresh test room if needed.')
    console.log('Disconnected. Resuming the same seat…')
    setTimeout(connect, 1000 * 2 ** retries++ + Math.random() * 500)
  }
}
cli.on('line', line => {
  const [cmd, arg] = line.trim().toLowerCase().split(/\s+/)
  if (cmd === 'quit') process.exit(0)
  else if (cmd === 'board') board()
  else if (cmd === 'step') play()
  else if (cmd === 'take' || cmd === 'undo') play(Number(arg) - 1, cmd === 'undo')
  else if (cmd === 'rematch') vote()
  else if (cmd === 'pause' || cmd === 'auto') {
    if (cmd === 'auto' && arg) {
      if (!validDelay(Number(arg))) return console.log('Use auto followed by 1 to 3600 seconds.')
      seconds = Number(arg)
    }
    automatic = cmd === 'auto'
    schedule()
    console.log(automatic ? 'Playing every ' + seconds + 's.' : 'Paused. Use step or auto to continue.')
    if (automatic && state?.winner && state.rematchVotes.length) vote()
  } else console.log(help)
})
connect()
