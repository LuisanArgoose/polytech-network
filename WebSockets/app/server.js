// Лабораторная работа: "Применение WebSockets"
// HTTP-сервер отдаёт index.html и одновременно поднимает WebSocket-сервер на том же порту.
// Запуск:  npm install  &&  npm start   ->  открой http://localhost:8080 в двух вкладках

const http = require('http');
const fs = require('fs');
const path = require('path');
const { WebSocketServer } = require('ws');

const PORT = 8080;

// 1. Обычный HTTP-сервер: отдаём единственную страницу index.html
const server = http.createServer((req, res) => {
    const rel = req.url === '/' ? 'index.html' : req.url.replace(/^\//, '');
    const file = path.join(__dirname, rel);

    fs.readFile(file, (err, data) => {
        if (err) {
            res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
            return res.end('Not found');
        }
        res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8' });
        res.end(data);
    });
});

// 2. WebSocket-сервер, использующий тот же HTTP-сервер (общий порт)
const wss = new WebSocketServer({ server });

wss.on('connection', (ws, req) => {
    const ip = req.socket.remoteAddress;
    console.log('Новое соединение:', ip);
    broadcast(`* ${ip} вошёл в чат`);

    ws.on('message', (data) => {
        const text = data.toString();
        console.log('Сообщение:', text);
        broadcast(text);
    });

    ws.on('close', () => {
        console.log('Отключился:', ip);
        broadcast(`* ${ip} покинул чат`);
    });
});

// Рассылка всем подключённым клиентам
function broadcast(text) {
    for (const client of wss.clients) {
        if (client.readyState === client.OPEN) client.send(text);
    }
}

server.listen(PORT, () => {
    console.log(`HTTP:  http://localhost:${PORT}`);
    console.log(`WS:    ws://localhost:${PORT}`);
    console.log('Открой http://localhost:8080 в двух вкладках и проверь синхронность.');
});
