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
  let c
  if (trio) {
    c = await client()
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
    if (c) assert.deepEqual(state, await c.read('state'))
    assert(!JSON.stringify(state).includes('keyHash'))
    return state
  }
  if (beforeStart) await beforeStart(a)
  const state = await move(a,{type:'start', seq:1})
  assert.equal(state.card.length,25)
  const index = state.card.findIndex(s => s.stat === 'manual')
  return { a,b,c,session,move,state,index }
}
function checkCounters(card) {
  const counters = card.filter(t => !['manual','free'].includes(t.stat))
    .map(t => t.stat === 'otWins' ? 'wins' : t.stat)
  const counts = {}
  for (const tile of card.filter(t => t.stat === 'manual'))
    counts[tile.category] = (counts[tile.category] || 0) + 1
  assert.deepEqual(counts,{play:5,finish:3,mechanic:2,wild:2,moment:card[12].stat === 'free' ? 5 : 6})
  assert.equal(new Set(card.map(t => t.label)).size,25)
  assert.deepEqual(counters.sort(), ['assists','demos','goals','saves','score','shots','wins'])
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
    const variants = [
      {label:'Score a goal',stat:'goals',target:1},
      {label:'Score 3 goals',stat:'goals',target:3},
      {label:'Get 500 points',stat:'score',target:500,singleMatch:true},
      {label:'Get 1200 points',stat:'score',target:1200}
    ]
    const first = await game('lockout', false, async host => {
      for (const bad of [
        [...custom.slice(0,22),...variants], custom.slice(0,24), [...custom,custom[0]],
        custom.map(t=>({...t,group:'same'})),
        [...custom,{...variants[0],group:'invalid'}],
        [...custom,{label:'Invalid',stat:'manual',category:'typo',target:1}],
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
    solo.send({type:'rematch',seq:++seq,checked:true})
    await solo.read('ack')
    const restart = await solo.read('state')
    assert.equal(restart.round,2)
    assert.equal(restart.players[0].wins,1)
    assert.equal(restart.result,null)
    const tags = defaults.filter(t=>t.detect).map(t=>t.detect)
    await saveTiles(custom.map((t,i)=>({...t,detect:tags[i]})))
    const team = await game('coop',true)
    // Use two detectable tiles on a line, then claim its remaining squares.
    const lines = Array.from({length:5},(_,row)=>[0,1,2,3,4].map(i=>5*row+i))
    const row = lines.find(line=>line.filter(i=>team.state.card[i].detect).length>=2 && !line.includes(12))
    const detected = row.filter(i=>team.state.card[i].detect).slice(0,2)
    const rest = row.filter(i=>!detected.includes(i))
    const detect = {type:'stats',match:'shared',stats:{},detected}
    const credit = await team.move(team.a,{...detect,seq:2})
    assert.equal(credit.players[0].automatic,2)
    assert.equal(credit.players[1].progress[detected[0]],1)
    await team.move(team.b,{...detect,seq:1})
    await team.move(team.c,manual(1,rest[0]))
    await team.move(team.c,manual(2,rest[1]))
    const win = await team.move(team.b,manual(2,rest[2]))
    assert.equal(win.winner,'team')
    assert.deepEqual(win.result.winningTiles,[rest[2]])
    assert.equal(win.result.matches,1)
    assert(win.result.elapsedSeconds>=0)
    assert.deepEqual(win.players.map(p=>[p.automatic,p.manual]),[[2,0],[0,1],[0,2]])
    const vote = (seq,checked=true)=>({type:'rematch',seq,checked})
    await team.move(team.a,vote(3))
    const waiting = await team.move(team.b,vote(3))
    assert.equal(waiting.winner,'team')
    assert.deepEqual(waiting.rematchVotes,[0,1])
    await team.move(team.a,vote(4,false))
    await team.move(team.c,vote(3))
    const nextTeam = await team.move(team.a,vote(5))
    assert.equal(nextTeam.round,2)
    assert.equal(nextTeam.winner,null)
    assert(nextTeam.players.every(p=>p.manual===0 && p.automatic===0 && p.wins===1))
    assert.deepEqual(nextTeam.rematchVotes,[])
    console.log('PASS shared detections, result breakdown, three-player rematch and withdrawal')
    await saveTiles([...custom.slice(0,23),...variants])
    const duel = await game('lockout')
    for (const stat of ['goals','score'])
      assert.equal(duel.state.card.filter(t => t.stat === stat).length,1)
    await saveTiles([...defaults,...custom])
    const next = await game('versus')
    assert.equal(next.state.card[12].stat,'free')
    assert.equal(new Set(next.state.card.map(t => t.label)).size,25)
    await saveTiles(defaults)
    for (const teamSize of [1,2,3]) {
      for (const difficulty of ['casual','standard','challenging']) {
        const host=await client()
        host.send({type:'create',mode:'solo',teamSize,difficulty,name:'Test'})
        await host.read('session')
        const deal=await host.read('state')
        assert.equal(deal.teamSize,teamSize)
        assert.equal(deal.difficulty,difficulty)
        assert.equal(deal.card.length,25)
        assert(deal.card.every(t=>t.minTeamSize<=teamSize))
        assert.equal(deal.card.filter(t=>t.stat==='assists').length,Number(teamSize>1))
        assert.equal(deal.card.filter(t=>t.category==='wild').length,{casual:0,standard:2,challenging:3}[difficulty])
        const groups = deal.card.map(t=>t.group).filter(Boolean)
        assert.equal(new Set(groups).size,groups.length)
        assert.equal(deal.card.filter(t=>t.category==='mechanic').length,{casual:0,standard:2,challenging:4}[difficulty])
        const automatic = deal.card.filter(t=>!['manual','free'].includes(t.stat))
        assert.equal(automatic.length,teamSize===1 ? 6 : 7)
        if (difficulty==='casual') assert(automatic.every(t=>t.difficulty===1))
        if (difficulty==='challenging') assert(automatic.every(t=>t.difficulty===3))
        host.send({type:'stats',seq:1,stats:{},match:'test',detected:[12]})
        assert.equal((await host.read('error')).error,'invalid_detection')
      }
    }
    console.log('PASS all playlist and difficulty combinations, invalid detection rejection')
    const single = await client()
    single.send({type:'create',mode:'solo',name:'Alex'})
    await single.read('session')
    checkCounters((await single.read('state')).card)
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
    checkCounters(shared.card)
    assert.deepEqual(shared.players[0].progress,shared.players[1].progress)
    assert.deepEqual(shared.players[0].progress,shared.players[2].progress)
    for (const [i,s] of shared.card.entries()) {
      if (s.stat === 'wins') assert.equal(shared.players[0].progress[i],1)
      if (s.stat === 'goals') assert.equal(shared.players[0].progress[i],Math.min(s.target,s.singleMatch ? 2 : 3))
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
    checkCounters(state.card)
    const invite = (seq,checked=true) => ({type:'rematch',seq,checked})
    assert.equal((await move(a,invite(seq++))).rematchBy,0)
    assert.equal((await move(a,invite(seq++,false))).rematchBy,-1)
    assert.equal((await move(a,invite(seq++))).winner,'Alex')
    const accept = invite(mode === 'lockout' ? 1 : 2)
    const fresh = await move(b,accept)
    checkCounters(fresh.card)
    assert.equal(fresh.code,state.code)
    assert.equal(fresh.round,2)
    assert.deepEqual(fresh.players.map(p=>p.wins),[1,0])
    assert.equal(fresh.result,null)
    assert(state.result.winningTiles.length>0)
    assert(state.result.matches>0)
    const old = new Set(state.card.map(t=>t.label))
    assert(!fresh.card.some(t=>t.stat!=='free' && old.has(t.label)))
    assert.equal(fresh.winner,null)
    assert.equal(fresh.rematchBy,-1)
    assert.deepEqual(fresh.owners,{})
    for (const player of fresh.players) {
      assert.deepEqual(player.claims,[])
      assert.deepEqual(player.progress,fresh.card.map(t => Number(t.stat === 'free')))
    }
    b.send(accept)
    await b.read('ack')
    const resumed = await move(a,manual(seq,fresh.card.findIndex(t => t.stat === 'manual')))
    assert.deepEqual(resumed.card,fresh.card)
    console.log('PASS',mode,'unique counters, ownership, win, finality and rematch')
  }
} finally {
  await stop()
  await rm(data,{recursive:true,force:true})
}

