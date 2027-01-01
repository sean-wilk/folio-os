// SPDX-License-Identifier: GPL-3.0-only
import { createServer } from 'node:http'
import { readFile } from 'node:fs/promises'
import { fileURLToPath } from 'node:url'
import { resolve } from 'node:path'
const files = new Map(Object.entries({
  'index.html':'text/html', 'demo.html':'text/html', 'style.css':'text/css',
  'live.js':'text/javascript', 'demo.js':'text/javascript', 'NOTICES.txt':'text/plain'
}))
export function preview() {
  return createServer(async (req,res) => {
    const name = req.url === '/' ? 'index.html' : req.url.slice(1)
    if (req.headers.host !== '127.0.0.1:'+req.socket.localPort ||
        req.method !== 'GET' || !files.has(name)) return res.writeHead(404).end()
    try {
      const data = await readFile(new URL('../out/installer/'+name,import.meta.url))
      res.writeHead(200,{
        'Content-Type':files.get(name)+'; charset=utf-8',
        'Content-Security-Policy':"frame-ancestors 'none'",
        'Permissions-Policy':'serial=(self)',
        'Cache-Control':'no-store',
        'X-Content-Type-Options':'nosniff',
      }).end(data)
    } catch { res.writeHead(404).end() }
  })
}
if (process.argv[1] && resolve(process.argv[1])===fileURLToPath(import.meta.url)) {
  const server = preview()
  server.listen(Number(process.env.PORT || 0),'127.0.0.1',() => console.log('http://127.0.0.1:'+server.address().port+'/'))
}
