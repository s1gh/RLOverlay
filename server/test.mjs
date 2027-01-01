// Run after dotnet build. Uses Node 24's built-in WebSocket client.
import { spawn } from 'node:child_process'
import { once } from 'node:events'
import { mkdtemp, rm, writeFile, readFile } from 'node:fs/promises'

import { join } from 'node:path'
import assert from 'node:assert/strict'
import { createInterface } from 'node:readline'
const memory = process.argv.includes('--memory')
const peers = new Map()

const data = await mkdtemp(join(process.cwd(), 'bingo-'))
const catalog = join(data, 'tiles.json')
const defaults = JSON.parse(await readFile('config/tiles.json', 'utf8'))
const saveTiles = tiles => writeFile(catalog, JSON.stringify(tiles))
process.env.BINGO_TILES = catalog
let server, url
const sockets = []
async function start() {
  if (memory) {
    server = spawn('dotnet', ['tests/bin/Debug/net10.0/Bridge.dll'],
      { env: { ...process.env, DATA_DIR: data }, stdio: ['pipe','pipe','inherit'] })
    const lines = createInterface({input:server.stdout})
    assert.equal((await once(lines,'line'))[0], 'ready')
    lines.on('line', line => {
      const i = line.indexOf(' ')
      peers.get(line.slice(0,i)).onmessage({data:line.slice(i+1)})
    })
    return
  }
  server = spawn('dotnet', ['bin/Debug/net10.0/Server.dll', '--urls', 'http://127.0.0.1:0'],
    { env: { ...process.env, DATA_DIR: data }, stdio: ['ignore','pipe','inherit'] })
  url = await new Promise((resolve, reject) => {
    const timer = setTimeout(() => reject(Error('startup timeout')), 10000)
    server.stdout.on('data', buf => {
      const match = String(buf).match(/http:\/\/127\.0\.0\.1:\d+/)
      if (match) { clearTimeout(timer); resolve(match[0]) }
    })
  })
  assert.equal((await fetch(url + '/health')).status, 200)
}
async function stop() {
  for (const ws of sockets.splice(0)) ws.close()
  if (server.exitCode === null) {
    const done = once(server, 'exit')
    server.kill()
    await done
  }
}
async function client() {
  const id = String(peers.size)
  const ws = memory ? {send: data => server.stdin.write(id+' '+data+'\n'), close() {}}
    : new WebSocket(url.replace('http:', 'ws:') + '/v1/ws')
  peers.set(id,ws)
  sockets.push(ws)
  const queue = []
  const waiters = []
  ws.onmessage = event => {
    const msg = JSON.parse(event.data)
    if (waiters.length) waiters.shift()(msg)
    else queue.push(msg)
  }
  if (!memory) await once(ws, 'open')
  return {
    send: msg => ws.send(JSON.stringify(msg)),
    async read(type) {
      const msg = queue.shift() ?? await new Promise((resolve, reject) => {
        const timer = setTimeout(() => reject(Error('missing ' + type)), 3000)
        waiters.push(m => { clearTimeout(timer); resolve(m) })
      })
      assert.equal(msg.type, type, JSON.stringify(msg).slice(0,120))
      return msg
    }
  }
}
async function game(mode, trio = false, beforeStart = null) {
  const a = await client(), b = await client()
  a.send({type:'create', mode, name:'Alex'})
  const session = await a.read('session')
  await a.read('state')
  a.send({type:'start',seq:1})
  assert.equal((await a.read('error')).error,'cannot_start')
  b.send({type:'join', code:session.code, name:'Sam'})
  await b.read('session')
  await b.read('state')
  await a.read('state')
  if (trio) {
    const c = await client()
    c.send({type:'join',code:session.code,name:'Chris'})
    await c.read('session')
    await c.read('state')
    await b.read('state')
    assert.equal((await a.read('state')).players.length,3)
  }
  b.send({type:'start', seq:1})
  assert.equal((await b.read('error')).error, 'cannot_start')
  async function move(player, action) {
    player.send(action)
    await player.read('ack')
    const state = await a.read('state')
    assert.deepEqual(state, await b.read('state'))
    assert(!JSON.stringify(state).includes('keyHash'))
    return state
  }
  if (beforeStart) await beforeStart(a)
  const state = await move(a,{type:'start', seq:1})
  assert.equal(state.card.length,25)
  const index = state.card.findIndex(s => s.stat === 'manual')
  return { a,b,session,move,state,index }
}
const manual = (seq,index,checked=true) => ({type:'manual',seq,index,checked})
const stats = (seq,goals) => ({type:'stats',seq,match:'same',stats:{goals,won:true}})
try {
  await saveTiles(defaults)
  await start()
  {
    const custom = Array.from({length:25}, (_,i) =>
      ({ label:'Custom tile '+i, shortLabel:'Pick '+i, stat:'manual', target:1 }))
    custom.push({label:'Skipped',stat:'manual',target:1,enabled:false})
    const first = await game('lockout', false, async host => {
      for (const bad of [
        custom.slice(0,24), [...custom,custom[0]],
        [...custom,{label:'Unknown',stat:'ghost',target:2}],
        [...custom,{label:'Bad target',stat:'goals',target:0}],
        [...custom,{label:'Typo',stat:'goals',target:1,singleMtch:true}]
      ]) {
        await saveTiles(bad)
        host.send({type:'start',seq:1})
        assert.equal((await host.read('error')).error,'invalid_tile_configuration')
      }
      await saveTiles(custom)
    })
    assert(first.state.card.every(s => s.shortLabel.startsWith('Pick ')))
    const solo = await client()
    solo.send({type:'create',mode:'solo',name:'Alex'})
    const session = await solo.read('session')
    const card = await solo.read('state')
    assert.equal(card.mode,'solo')
    assert.equal(card.players.length,1)
    assert.equal(card.card.length,25)
    assert.equal(card.card[12].stat,'free')
    const visitor = await client()
    visitor.send({type:'join',code:session.code,name:'Sam'})
    assert.equal((await visitor.read('error')).error,'closed')
    let seq = 0
    for (const index of [0,6,18,24]) {
      solo.send(manual(++seq,index))
      await solo.read('ack')
      const state = await solo.read('state')
      assert.equal(state.winner,index === 24 ? 'Alex' : null)
    }
    console.log('PASS solo instant deal, private room and diagonal win')
    await saveTiles([...defaults,...custom])
    const next = await game('versus')
    assert.equal(next.state.card[12].stat,'free')
    assert.equal(new Set(next.state.card.map(t => t.label)).size,25)
    await saveTiles(defaults)
    const unchanged = await first.move(first.a,manual(2,0))
    assert.deepEqual(unchanged.card,first.state.card)
    console.log('PASS edited catalog, validation, sampling, disabled tiles and active card isolation')
  }
  {
    const { a,b,session,move,index } = await game('coop',true)
    await move(a,manual(2,index))
    b.send(manual(1,index,false))
    assert.equal((await b.read('error')).error,'not_yours')
    await move(a,manual(3,index,false))
    await move(a,stats(4,2))
    a.send(stats(4,2))
    await a.read('ack')
    const shared = await move(b,stats(1,1))
    assert.deepEqual(shared.players[0].progress,shared.players[1].progress)
    assert.deepEqual(shared.players[0].progress,shared.players[2].progress)
    for (const [i,s] of shared.card.entries()) {
      if (s.stat === 'wins') assert.equal(shared.players[0].progress[i],1)
      if (s.stat === 'goals') assert.equal(shared.players[0].progress[i],s.singleMatch ? 2 : 3)
    }
    await stop()
    await start()
    const c = await client()
    c.send({type:'resume',code:session.code,token:'invalid'})
    assert.equal((await c.read('error')).error,'invalid_session')
    c.send({type:'resume',code:session.code,token:session.token})
    assert.equal((await c.read('session')).seq,4)
    assert.deepEqual((await c.read('state')).players[0].progress,shared.players[0].progress)
    console.log('PASS co-op, undo, duplicate, restart and token recovery')
  }
  for (const mode of ['versus','lockout']) {
    const { a,b,move,index } = await game(mode)
    let state = await move(a,manual(2,index))
    assert.equal(state.players[1].progress[index],0)
    if (mode === 'lockout') {
      b.send(manual(1,index))
      assert.equal((await b.read('error')).error,'claimed')
    } else await move(b,manual(1,index))
    let seq = 3
    for (const match of ['one','two']) {
      if (state.winner) break
      state = await move(a,{type:'stats',seq:seq++,match,stats:{
        goals:10,assists:5,saves:7,shots:12,demos:5,score:1500,won:true,overtime:true
      }})
    }
    for (const [i,s] of state.card.entries()) {
      if (state.winner) break
      if (s.stat === 'manual' && i !== index) state = await move(a,manual(seq++,i))
    }
    assert.equal(state.winner,'Alex')
    a.send(manual(seq,index,false))
    assert.equal((await a.read('error')).error,'finished')
    console.log('PASS',mode,'ownership, win and finality')
  }
} finally {
  await stop()
  await rm(data,{recursive:true,force:true})
}

