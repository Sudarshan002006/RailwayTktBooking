/* ==========================================================================
   RailCounter — Railway Reservation Engine & Booking Desk Controller
   Plain JavaScript (No Frameworks)
   - Per-train ConfirmedLinkedList (10 seats, sorted 1..10)
   - Per-train WaitingQueue (FIFO linked list, max 5 slots WL-1..WL-5)
   - Unique global PNRs, station-to-station search, auto-promotion, saved data
   ========================================================================== */

const MAX_CONFIRMED_SEATS = 10;
const MAX_WAITING_LIST = 5;
const STORAGE_KEY = 'railcounter_state_v3';
const THEME_KEY = 'railcounter_theme_v1';

export const STATIONS = [
  { code: 'NDLS', name: 'New Delhi' },
  { code: 'MMCT', name: 'Mumbai Central' },
  { code: 'JP', name: 'Jaipur Jn' },
  { code: 'PUNE', name: 'Pune Jn' },
  { code: 'MAS', name: 'Chennai Central' },
  { code: 'SBC', name: 'Bengaluru City' },
  { code: 'ADI', name: 'Ahmedabad Jn' },
  { code: 'HWH', name: 'Howrah Jn' },
];

export const TRAINS = [
  {
    id: '12001',
    number: '12001',
    name: 'Shatabdi Express',
    fromCode: 'NDLS',
    fromName: 'New Delhi',
    toCode: 'JP',
    toName: 'Jaipur Jn',
    depart: '06:00',
    arrive: '10:25',
    duration: '4h 25m',
    distanceKm: 308,
    fare: 920,
    coach: 'A1',
  },
  {
    id: '22436',
    number: '22436',
    name: 'Vande Bharat Express',
    fromCode: 'NDLS',
    fromName: 'New Delhi',
    toCode: 'MMCT',
    toName: 'Mumbai Central',
    depart: '06:15',
    arrive: '18:45',
    duration: '12h 30m',
    distanceKm: 1384,
    fare: 2890,
    coach: 'A1',
  },
  {
    id: '12951',
    number: '12951',
    name: 'Mumbai Rajdhani',
    fromCode: 'MMCT',
    fromName: 'Mumbai Central',
    toCode: 'NDLS',
    toName: 'New Delhi',
    depart: '17:00',
    arrive: '08:32',
    duration: '15h 32m',
    distanceKm: 1384,
    fare: 2450,
    coach: 'A1',
  },
  {
    id: '12123',
    number: '12123',
    name: 'Deccan Queen',
    fromCode: 'MMCT',
    fromName: 'Mumbai Central',
    toCode: 'PUNE',
    toName: 'Pune Jn',
    depart: '17:10',
    arrive: '20:25',
    duration: '3h 15m',
    distanceKm: 192,
    fare: 640,
    coach: 'A1',
  },
  {
    id: '12007',
    number: '12007',
    name: 'Southern Shatabdi',
    fromCode: 'MAS',
    fromName: 'Chennai Central',
    toCode: 'SBC',
    toName: 'Bengaluru City',
    depart: '06:00',
    arrive: '10:50',
    duration: '4h 50m',
    distanceKm: 362,
    fare: 1080,
    coach: 'A1',
  },
  {
    id: '20901',
    number: '20901',
    name: 'Gujarat Vande Bharat',
    fromCode: 'MMCT',
    fromName: 'Mumbai Central',
    toCode: 'ADI',
    toName: 'Ahmedabad Jn',
    depart: '06:10',
    arrive: '11:35',
    duration: '5h 25m',
    distanceKm: 491,
    fare: 1420,
    coach: 'A1',
  },
  {
    id: '12301',
    number: '12301',
    name: 'Howrah Rajdhani',
    fromCode: 'HWH',
    fromName: 'Howrah Jn',
    toCode: 'NDLS',
    toName: 'New Delhi',
    depart: '16:50',
    arrive: '10:05',
    duration: '17h 15m',
    distanceKm: 1447,
    fare: 2780,
    coach: 'A1',
  },
  {
    id: '12261',
    number: '12261',
    name: 'Duronto Express',
    fromCode: 'MMCT',
    fromName: 'Mumbai Central',
    toCode: 'HWH',
    toName: 'Howrah Jn',
    depart: '17:15',
    arrive: '20:15',
    duration: '27h 00m',
    distanceKm: 1968,
    fare: 3120,
    coach: 'A1',
  },
];

function getTrain(trainId) {
  return TRAINS.find((t) => t.id === trainId) || TRAINS[0];
}

function getDefaultDate() {
  const d = new Date();
  d.setDate(d.getDate() + 1);
  return d.toISOString().slice(0, 10);
}

/* --------------------------------------------------------------------------
   1. Data Structures: Sorted Singly Linked List & FIFO Linked Queue
   -------------------------------------------------------------------------- */

class TicketNode {
  constructor(ticket) {
    this.ticket = ticket;
    this.next = null;
  }
}

class ConfirmedLinkedList {
  constructor() {
    this.head = null;
    this.count = 0;
  }

  clear() {
    this.head = null;
    this.count = 0;
  }

  isSeatOccupied(seatNo) {
    let curr = this.head;
    while (curr !== null) {
      if (curr.ticket.seatOrPos === seatNo) return true;
      curr = curr.next;
    }
    return false;
  }

  findLowestFreeSeat() {
    for (let seat = 1; seat <= MAX_CONFIRMED_SEATS; seat++) {
      if (!this.isSeatOccupied(seat)) return seat;
    }
    return 0;
  }

  insertSorted(ticket) {
    if (this.count >= MAX_CONFIRMED_SEATS) return false;
    const node = new TicketNode({ ...ticket, status: 'CONFIRMED' });
    if (this.head === null || node.ticket.seatOrPos < this.head.ticket.seatOrPos) {
      node.next = this.head;
      this.head = node;
    } else {
      let curr = this.head;
      while (curr.next !== null && curr.next.ticket.seatOrPos < node.ticket.seatOrPos) {
        curr = curr.next;
      }
      node.next = curr.next;
      curr.next = node;
    }
    this.count += 1;
    return true;
  }

  findBySeat(seatNo) {
    let curr = this.head;
    while (curr !== null) {
      if (curr.ticket.seatOrPos === seatNo) return curr.ticket;
      curr = curr.next;
    }
    return null;
  }

  findByPnr(pnr) {
    let curr = this.head;
    while (curr !== null) {
      if (curr.ticket.pnr === pnr) return curr.ticket;
      curr = curr.next;
    }
    return null;
  }

  removeByPnr(pnr) {
    let prev = null;
    let curr = this.head;
    while (curr !== null) {
      if (curr.ticket.pnr === pnr) {
        if (prev === null) this.head = curr.next;
        else prev.next = curr.next;
        this.count -= 1;
        return curr.ticket;
      }
      prev = curr;
      curr = curr.next;
    }
    return null;
  }

  toArray() {
    const list = [];
    let curr = this.head;
    while (curr !== null) {
      list.push(curr.ticket);
      curr = curr.next;
    }
    return list;
  }
}

class WaitingQueue {
  constructor() {
    this.front = null;
    this.rear = null;
    this.count = 0;
  }

  clear() {
    this.front = null;
    this.rear = null;
    this.count = 0;
  }

  enqueue(ticket) {
    if (this.count >= MAX_WAITING_LIST) return false;
    const node = new TicketNode({
      ...ticket,
      status: 'WAITING',
      seatOrPos: this.count + 1,
    });
    if (this.rear === null) {
      this.front = node;
      this.rear = node;
    } else {
      this.rear.next = node;
      this.rear = node;
    }
    this.count += 1;
    return true;
  }

  dequeue() {
    if (this.front === null) return null;
    const first = this.front;
    this.front = first.next;
    if (this.front === null) this.rear = null;
    first.next = null;
    this.count -= 1;
    this.reindex();
    return first.ticket;
  }

  removeByPnr(pnr) {
    let prev = null;
    let curr = this.front;
    while (curr !== null) {
      if (curr.ticket.pnr === pnr) {
        if (prev === null) this.front = curr.next;
        else prev.next = curr.next;
        if (curr === this.rear) this.rear = prev;
        this.count -= 1;
        this.reindex();
        return curr.ticket;
      }
      prev = curr;
      curr = curr.next;
    }
    return null;
  }

  findByPnr(pnr) {
    let curr = this.front;
    while (curr !== null) {
      if (curr.ticket.pnr === pnr) return curr.ticket;
      curr = curr.next;
    }
    return null;
  }

  reindex() {
    let curr = this.front;
    let pos = 1;
    while (curr !== null) {
      curr.ticket.seatOrPos = pos;
      pos += 1;
      curr = curr.next;
    }
  }

  toArray() {
    const list = [];
    let curr = this.front;
    while (curr !== null) {
      list.push(curr.ticket);
      curr = curr.next;
    }
    return list;
  }
}

/* --------------------------------------------------------------------------
   2. Reservation Engine
   -------------------------------------------------------------------------- */

export class ReservationEngine {
  constructor() {
    this.pools = new Map();
    for (const train of TRAINS) {
      this.pools.set(train.id, {
        confirmed: new ConfirmedLinkedList(),
        waiting: new WaitingQueue(),
      });
    }
    this.nextPnrSeq = 1001;
  }

  static validateName(raw) {
    const name = String(raw || '').trim();
    if (name.length < 2) {
      return { ok: false, error: 'Enter the passenger name (at least 2 letters).' };
    }
    if (name.length > 60) {
      return { ok: false, error: 'Keep the name under 60 characters.' };
    }
    if (name.includes('|')) {
      return { ok: false, error: 'Please remove the "|" symbol from the name.' };
    }
    for (let i = 0; i < name.length; i++) {
      const c = name.charCodeAt(i);
      if (c < 32 || c > 126) {
        return { ok: false, error: 'Use standard letters, numbers, and spaces only.' };
      }
    }
    return { ok: true, value: name };
  }

  static validateAge(raw) {
    const str = String(raw ?? '').trim();
    if (!/^[0-9]+$/.test(str)) {
      return { ok: false, error: 'Enter age as a whole number between 1 and 120.' };
    }
    const age = Number.parseInt(str, 10);
    if (age < 1 || age > 120) {
      return { ok: false, error: 'Age must be between 1 and 120.' };
    }
    return { ok: true, value: age };
  }

  static validateGender(raw) {
    const g = String(raw || '').trim().toUpperCase();
    if (g === 'M' || g === 'F' || g === 'O') return { ok: true, value: g };
    return { ok: false, error: 'Choose Male, Female, or Other.' };
  }

  static normalizePnr(raw) {
    const clean = String(raw || '').trim().toUpperCase();
    if (!clean) {
      return { ok: false, error: 'Enter a PNR number to look up, such as PNR1001.' };
    }
    if (!/^PNR[0-9]+$/.test(clean) || clean.length >= 16) {
      return { ok: false, error: 'That does not look like a PNR. Use PNR followed by digits, like PNR1001.' };
    }
    return { ok: true, value: clean };
  }

  getPool(trainId) {
    return this.pools.get(trainId) || this.pools.get(TRAINS[0].id);
  }

  searchTrains(fromCode, toCode) {
    return TRAINS.filter((train) => {
      const fromOk = !fromCode || fromCode === 'ALL' || train.fromCode === fromCode;
      const toOk = !toCode || toCode === 'ALL' || train.toCode === toCode;
      return fromOk && toOk;
    });
  }

  availableSeats(trainId) {
    return MAX_CONFIRMED_SEATS - this.getPool(trainId).confirmed.count;
  }

  availableWaiting(trainId) {
    return MAX_WAITING_LIST - this.getPool(trainId).waiting.count;
  }

  findByPnr(rawPnr) {
    const check = ReservationEngine.normalizePnr(rawPnr);
    if (!check.ok) return null;
    for (const pool of this.pools.values()) {
      const hit = pool.confirmed.findByPnr(check.value) || pool.waiting.findByPnr(check.value);
      if (hit) return hit;
    }
    return null;
  }

  listConfirmed(trainFilter = 'ALL') {
    const out = [];
    for (const train of TRAINS) {
      if (trainFilter !== 'ALL' && train.id !== trainFilter) continue;
      out.push(...this.getPool(train.id).confirmed.toArray());
    }
    return out;
  }

  listWaiting(trainFilter = 'ALL') {
    const out = [];
    for (const train of TRAINS) {
      if (trainFilter !== 'ALL' && train.id !== trainFilter) continue;
      out.push(...this.getPool(train.id).waiting.toArray());
    }
    return out;
  }

  bookTicket(trainId, rawName, rawAge, rawGender, journeyDate = getDefaultDate()) {
    const train = getTrain(trainId);
    const pool = this.getPool(train.id);

    const nameCheck = ReservationEngine.validateName(rawName);
    const ageCheck = ReservationEngine.validateAge(rawAge);
    const genderCheck = ReservationEngine.validateGender(rawGender);
    const dateStr = String(journeyDate || '').trim();
    const dateOk = /^\d{4}-\d{2}-\d{2}$/.test(dateStr);

    if (!nameCheck.ok || !ageCheck.ok || !genderCheck.ok || !dateOk) {
      return {
        ok: false,
        code: 'INVALID_INPUT',
        fieldErrors: {
          name: nameCheck.ok ? '' : nameCheck.error,
          age: ageCheck.ok ? '' : ageCheck.error,
          gender: genderCheck.ok ? '' : genderCheck.error,
          date: dateOk ? '' : 'Pick a valid journey date.',
        },
      };
    }

    const freeSeat = pool.confirmed.findLowestFreeSeat();
    if (freeSeat === 0 && pool.waiting.count >= MAX_WAITING_LIST) {
      return {
        ok: false,
        code: 'FULL',
        message: `All 10 seats and all 5 waiting slots on ${train.number} ${train.name} are taken. Pick another train or try again after a cancellation.`,
      };
    }

    const pnr = `PNR${this.nextPnrSeq}`;
    if (freeSeat > 0) {
      const ticket = {
        pnr,
        trainId: train.id,
        journeyDate: dateStr,
        name: nameCheck.value,
        age: ageCheck.value,
        gender: genderCheck.value,
        seatOrPos: freeSeat,
        status: 'CONFIRMED',
      };
      pool.confirmed.insertSorted(ticket);
      this.nextPnrSeq += 1;
      return { ok: true, code: 'CONFIRMED', ticket };
    }

    const ticket = {
      pnr,
      trainId: train.id,
      journeyDate: dateStr,
      name: nameCheck.value,
      age: ageCheck.value,
      gender: genderCheck.value,
      seatOrPos: pool.waiting.count + 1,
      status: 'WAITING',
    };
    pool.waiting.enqueue(ticket);
    this.nextPnrSeq += 1;
    return { ok: true, code: 'WAITING', ticket };
  }

  cancelTicket(rawPnr) {
    const check = ReservationEngine.normalizePnr(rawPnr);
    if (!check.ok) {
      return { ok: false, code: 'INVALID_PNR', message: check.error };
    }

    for (const [trainId, pool] of this.pools.entries()) {
      const cancelledConf = pool.confirmed.removeByPnr(check.value);
      if (cancelledConf) {
        const freedSeat = cancelledConf.seatOrPos;
        let promoted = null;
        if (pool.waiting.count > 0) {
          const nextInLine = pool.waiting.dequeue();
          if (nextInLine) {
            promoted = {
              ...nextInLine,
              status: 'CONFIRMED',
              seatOrPos: freedSeat,
            };
            pool.confirmed.insertSorted(promoted);
          }
        }
        return {
          ok: true,
          code: 'CANCELLED_CONFIRMED',
          trainId,
          cancelled: cancelledConf,
          promoted,
        };
      }

      const cancelledWait = pool.waiting.removeByPnr(check.value);
      if (cancelledWait) {
        return {
          ok: true,
          code: 'CANCELLED_WAITING',
          trainId,
          cancelled: cancelledWait,
          promoted: null,
        };
      }
    }

    return {
      ok: false,
      code: 'NOT_FOUND',
      message: `We could not find ${check.value} in our records. Check the PNR on the ticket stub or look in the Confirmed and Waiting registers.`,
    };
  }

  clearAll() {
    for (const pool of this.pools.values()) {
      pool.confirmed.clear();
      pool.waiting.clear();
    }
    this.nextPnrSeq = 1001;
  }

  serialize() {
    const trains = {};
    for (const [id, pool] of this.pools.entries()) {
      trains[id] = {
        confirmed: pool.confirmed.toArray(),
        waiting: pool.waiting.toArray(),
      };
    }
    return JSON.stringify({ nextPnrSeq: this.nextPnrSeq, trains });
  }

  hydrate(raw) {
    this.clearAll();
    if (!raw) return false;
    try {
      const data = JSON.parse(raw);
      if (typeof data.nextPnrSeq === 'number' && data.nextPnrSeq >= 1001) {
        this.nextPnrSeq = data.nextPnrSeq;
      }
      if (data.trains && typeof data.trains === 'object') {
        for (const train of TRAINS) {
          const entry = data.trains[train.id];
          if (!entry) continue;
          const pool = this.getPool(train.id);
          if (Array.isArray(entry.confirmed)) {
            for (const t of entry.confirmed) {
              if (
                t &&
                typeof t.seatOrPos === 'number' &&
                t.seatOrPos >= 1 &&
                t.seatOrPos <= MAX_CONFIRMED_SEATS &&
                !pool.confirmed.isSeatOccupied(t.seatOrPos)
              ) {
                pool.confirmed.insertSorted({ ...t, trainId: train.id });
              }
            }
          }
          if (Array.isArray(entry.waiting)) {
            for (const t of entry.waiting) {
              if (t && pool.waiting.count < MAX_WAITING_LIST) {
                pool.waiting.enqueue({ ...t, trainId: train.id });
              }
            }
          }
          pool.waiting.reindex();
        }
      }
      return true;
    } catch {
      return false;
    }
  }

  seedStarter() {
    this.clearAll();
    const date = getDefaultDate();
    const starter = [
      ['12001', 'Aarav Sharma', 24, 'M'],
      ['12001', 'Priya Patel', 29, 'F'],
      ['12001', 'Rohan Verma', 35, 'M'],
      ['12001', 'Meera Nair', 27, 'F'],
      ['12001', 'Kabir Rao', 41, 'M'],
      ['22436', 'Ananya Iyer', 22, 'F'],
      ['22436', 'Vikram Singh', 33, 'M'],
      ['12123', 'Arjun Mehta', 26, 'M'],
    ];
    for (const [tid, n, a, g] of starter) {
      this.bookTicket(tid, n, a, g, date);
    }
  }

  fillTrainWithWaiting(trainId) {
    const pool = this.getPool(trainId);
    pool.confirmed.clear();
    pool.waiting.clear();
    const date = getDefaultDate();
    const names = [
      ['Aarav Sharma', 24, 'M'],
      ['Priya Patel', 29, 'F'],
      ['Rohan Verma', 35, 'M'],
      ['Meera Nair', 27, 'F'],
      ['Kabir Rao', 41, 'M'],
      ['Ananya Iyer', 22, 'F'],
      ['Vikram Singh', 33, 'M'],
      ['Neha Gupta', 30, 'F'],
      ['Arjun Mehta', 26, 'M'],
      ['Divya Menon', 38, 'F'],
      ['Siddharth Roy', 31, 'M'],
      ['Kavya Joshi', 25, 'F'],
      ['Manish Tiwari', 44, 'M'],
    ];
    for (const [n, a, g] of names) {
      this.bookTicket(trainId, n, a, g, date);
    }
  }
}

/* --------------------------------------------------------------------------
   3. Escaping & Printed Ticket Stub Renderer
   -------------------------------------------------------------------------- */

function escapeHtml(val) {
  return String(val ?? '')
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;')
    .replace(/'/g, '&#39;');
}

function padSeat(n) {
  return String(n).padStart(2, '0');
}

function genderText(code) {
  if (code === 'M') return 'Male';
  if (code === 'F') return 'Female';
  return 'Other';
}

function berthSide(seatNo) {
  return seatNo % 2 === 1 ? 'Lower / Window' : 'Upper / Aisle';
}

function formatDate(iso) {
  if (!iso) return 'Tomorrow';
  const parts = iso.split('-').map(Number);
  if (parts.length !== 3 || parts.some(Number.isNaN)) return iso;
  return new Date(parts[0], parts[1] - 1, parts[2]).toLocaleDateString('en-IN', {
    day: '2-digit',
    month: 'short',
    year: 'numeric',
  });
}

function buildBarcodeSvg(pnr) {
  let rects = '';
  let x = 6;
  const seed = `${pnr}-IR-COUNTER`;
  for (let i = 0; i < seed.length && x < 284; i++) {
    const ch = seed.charCodeAt(i);
    const w1 = (ch % 3) + 1.4;
    const g1 = ((ch >> 2) % 2) + 1.8;
    const w2 = ((ch >> 4) % 2) + 1.2;
    const g2 = ((ch >> 1) % 3) + 1.5;
    rects += `<rect x="${x.toFixed(1)}" y="2" width="${w1.toFixed(1)}" height="32" fill="#14171d"/>`;
    x += w1 + g1;
    if (x + w2 < 290) {
      rects += `<rect x="${x.toFixed(1)}" y="2" width="${w2.toFixed(1)}" height="32" fill="#14171d"/>`;
      x += w2 + g2;
    }
  }
  return `<svg viewBox="0 0 294 36" preserveAspectRatio="none" role="img" aria-label="Ticket barcode for ${escapeHtml(pnr)}">${rects}</svg>`;
}

function buildRouteArcSvg(distanceKm) {
  return `
    <svg class="stub-route-arc" viewBox="0 0 320 46" fill="none" role="img" aria-label="Route distance ${distanceKm} kilometres">
      <path d="M 22 36 Q 82 10 130 26 T 298 14" stroke="#ea4c14" stroke-width="1.8" stroke-linecap="round" fill="none" />
      <circle cx="22" cy="36" r="5" fill="#14171d" />
      <circle cx="22" cy="36" r="2" fill="#ffffff" />
      <circle cx="298" cy="14" r="5.5" fill="#ea4c14" />
      <circle cx="298" cy="14" r="2.2" fill="#ffffff" />
      <text x="160" y="13" text-anchor="middle" fill="#667085" font-family="IBM Plex Mono, monospace" font-size="11" font-weight="600">${distanceKm} KM</text>
    </svg>
  `;
}

function buildTrainVectorSvg() {
  return `
    <svg width="68" height="28" viewBox="0 0 68 28" fill="none" aria-hidden="true">
      <path d="M8 22H52C57 22 61 19 63 14.5C64 12.2 62.6 9.5 60 8.8L41 5H10C7.8 5 6 6.8 6 9V20C6 21.1 6.9 22 8 22Z" stroke="#ffffff" stroke-width="1.8" stroke-linejoin="round" />
      <path d="M39 5.5L56 10.5C58 11.1 58.6 13.5 56.8 14.6L48 16H36V9.5C36 7.4 37.3 5.8 39 5.5Z" fill="#ffffff" fill-opacity="0.22" stroke="#ffffff" stroke-width="1.4" />
      <path d="M12 11H28M12 15H28" stroke="#ffffff" stroke-width="1.6" stroke-linecap="round" />
      <path d="M4 25H64" stroke="#ffffff" stroke-width="1.4" stroke-linecap="round" stroke-opacity="0.7" />
    </svg>
  `;
}

function renderTicketStub(ticket, options = {}) {
  const train = getTrain(ticket.trainId);
  const { showActions = true, heading = 'BOARDING PASS · INDIAN RAILWAYS' } = options;
  const isConfirmed = ticket.status === 'CONFIRMED';
  const seatDesc = isConfirmed
    ? `Coach ${train.coach} · Seat ${padSeat(ticket.seatOrPos)} (${berthSide(ticket.seatOrPos)})`
    : `Waiting Position WL-${ticket.seatOrPos}`;

  return `
    <article class="ticket-stub" aria-label="Boarding pass ${escapeHtml(ticket.pnr)}">
      <div class="stub-arc-top">
        <div class="stub-arc-header">
          <span class="stub-railway mono">${escapeHtml(heading)}</span>
          <span class="stub-stamp ${isConfirmed ? 'stamp-confirmed' : 'stamp-waiting'}">
            ${isConfirmed ? 'CONFIRMED' : `WAITING · WL-${ticket.seatOrPos}`}
          </span>
        </div>

        ${buildRouteArcSvg(train.distanceKm)}

        <div class="stub-codes-row">
          <div>
            <span class="stub-station-code">${escapeHtml(train.fromCode)}</span>
            <span class="stub-station-name">${escapeHtml(train.fromName)}</span>
          </div>
          <span class="stub-duration-badge">${escapeHtml(train.duration)}</span>
          <div class="stub-route-right">
            <span class="stub-station-code">${escapeHtml(train.toCode)}</span>
            <span class="stub-station-name">${escapeHtml(train.toName)}</span>
          </div>
        </div>
      </div>

      <div class="stub-orange-band">
        <div class="stub-orange-top">
          <div>
            <span class="stub-time-label">Depart</span>
            <span class="stub-time-val">${escapeHtml(train.depart)}</span>
          </div>
          <div class="stub-train-icon">
            ${buildTrainVectorSvg()}
          </div>
          <div class="stub-time-right">
            <span class="stub-time-label">Arrive</span>
            <span class="stub-time-val">${escapeHtml(train.arrive)}</span>
          </div>
        </div>

        <div class="stub-orange-bottom">
          <div>
            <span class="stub-time-label">Journey Date</span>
            <span class="stub-date-text mono">${escapeHtml(formatDate(ticket.journeyDate))}</span>
          </div>
          <div>
            <span class="stub-time-label">PNR Number</span>
            <span class="stub-pnr-big">${escapeHtml(ticket.pnr)}</span>
          </div>
          <div class="stub-time-right">
            <span class="stub-time-label">Service</span>
            <span class="stub-train-meta mono">${escapeHtml(train.number)} ${escapeHtml(train.name)}</span>
          </div>
        </div>
      </div>

      <div class="stub-perforation" aria-hidden="true">
        <div class="stub-dash"></div>
      </div>

      <div class="stub-details">
        <dl class="stub-grid">
          <div>
            <dt>Passenger</dt>
            <dd>${escapeHtml(ticket.name)}</dd>
          </div>
          <div>
            <dt>${isConfirmed ? 'Assigned Berth' : 'Queue Priority'}</dt>
            <dd class="mono">${escapeHtml(seatDesc)}</dd>
          </div>
          <div>
            <dt>Age / Gender</dt>
            <dd>${escapeHtml(ticket.age)} yrs · ${escapeHtml(genderText(ticket.gender))}</dd>
          </div>
        </dl>

        <div class="stub-barcode">
          ${buildBarcodeSvg(ticket.pnr)}
          <span class="stub-serial">${escapeHtml(ticket.pnr)} · ${escapeHtml(train.number)} · ${escapeHtml(train.fromCode)}-${escapeHtml(train.toCode)} · ₹${train.fare}</span>
        </div>

        <div class="stub-actions">
          <button type="button" class="btn btn-signal btn-compact" data-copy-pnr="${escapeHtml(ticket.pnr)}">
            <span>Copy PNR</span>
          </button>
          ${
            showActions
              ? `
            <button type="button" class="btn btn-outline btn-compact" data-goto-cancel="${escapeHtml(ticket.pnr)}">
              Cancel Ticket
            </button>
            <a href="#${isConfirmed ? 'confirmed' : 'waiting'}" class="btn btn-outline btn-compact" data-nav="${isConfirmed ? 'confirmed' : 'waiting'}">
              Open ${isConfirmed ? 'Confirmed Chart' : 'Waiting Register'}
            </a>
          `
              : ''
          }
        </div>
      </div>
    </article>
  `;
}

/* --------------------------------------------------------------------------
   4. Browser Controller
   -------------------------------------------------------------------------- */

function initCounter() {
  if (typeof document === 'undefined') return;

  const engine = new ReservationEngine();
  const PAGES = new Set(['home', 'book', 'cancel', 'status', 'confirmed', 'waiting']);

  const saved = window.localStorage.getItem(STORAGE_KEY);
  if (!saved || !engine.hydrate(saved)) {
    engine.seedStarter();
    saveState();
  }

  let currentPage = 'home';
  let activeTrainId = TRAINS[0].id;
  let selectedSeat = 1;
  let searchFrom = 'ALL';
  let searchTo = 'ALL';
  let journeyDate = getDefaultDate();
  let pendingCancelPnr = null;
  let isBusy = false;

  // Navigation & Global DOM
  const views = Array.from(document.querySelectorAll('.view'));
  const navLinks = Array.from(document.querySelectorAll('[data-nav]'));
  const dispatchRail = document.getElementById('dispatch-rail');
  const railBackdrop = document.getElementById('rail-backdrop');
  const railCloseBtn = document.getElementById('rail-close-btn');
  const menuToggle = document.getElementById('menu-toggle');
  const themeToggle = document.getElementById('theme-toggle');
  const themeLabel = document.getElementById('theme-toggle-label');
  const toastRegion = document.getElementById('toast-region');
  const topTrainPill = document.getElementById('top-train-pill');
  const topRoutePill = document.getElementById('top-route-pill');
  const quickPnrForm = document.getElementById('quick-pnr-form');
  const quickPnrInput = document.getElementById('quick-pnr-input');

  // Home DOM
  const stationForm = document.getElementById('station-search-form');
  const searchFromEl = document.getElementById('search-from');
  const searchToEl = document.getElementById('search-to');
  const searchDateEl = document.getElementById('search-date');
  const swapBtn = document.getElementById('swap-stations-btn');
  const resultsMeta = document.getElementById('train-results-meta');
  const boardBody = document.getElementById('departure-board-body');

  const activeKicker = document.getElementById('active-train-kicker');
  const homeTrainSelect = document.getElementById('home-train-select');
  const kpiAvailable = document.getElementById('kpi-available');
  const kpiConfirmed = document.getElementById('kpi-confirmed');
  const kpiWaiting = document.getElementById('kpi-waiting');
  const kpiAvailableNote = document.getElementById('kpi-available-note');
  const kpiWaitingNote = document.getElementById('kpi-waiting-note');
  const coachChartLabel = document.getElementById('coach-chart-label');
  const coachCarCode = document.getElementById('coach-car-code');
  const coachSeatMap = document.getElementById('coach-seat-map');
  const coachTrainRail = document.getElementById('coach-train-rail');
  const inspectorBadge = document.getElementById('inspector-badge');
  const seatInspectorBody = document.getElementById('seat-inspector-body');
  const homeWaitingPreview = document.getElementById('home-waiting-preview');

  // Book DOM
  const bookGuidance = document.getElementById('book-clerk-guidance');
  const bookAlert = document.getElementById('book-alert');
  const bookForm = document.getElementById('book-form');
  const bookTrainEl = document.getElementById('book-train');
  const bookDateEl = document.getElementById('book-date');
  const bookNameEl = document.getElementById('book-name');
  const bookAgeEl = document.getElementById('book-age');
  const bookGenderEl = document.getElementById('book-gender');
  const bookSubmitBtn = document.getElementById('book-submit-btn');
  const bookFareInline = document.getElementById('book-fare-inline');
  const bookedTicketContainer = document.getElementById('booked-ticket-container');
  const slipTrainNo = document.getElementById('slip-train-no');
  const slipRouteText = document.getElementById('slip-route-text');
  const slipTimingText = document.getElementById('slip-timing-text');
  const slipOpenSeats = document.getElementById('slip-open-seats');
  const slipWlCount = document.getElementById('slip-wl-count');
  const slipNextSeat = document.getElementById('slip-next-seat');
  const slipFare = document.getElementById('slip-fare');
  const slipClerkMsg = document.getElementById('slip-clerk-message');

  // Cancel DOM
  const cancelAlert = document.getElementById('cancel-alert');
  const cancelLookupForm = document.getElementById('cancel-lookup-form');
  const cancelPnrEl = document.getElementById('cancel-pnr-input');
  const cancelLookupBtn = document.getElementById('cancel-lookup-btn');
  const cancelConfirmPanel = document.getElementById('cancel-confirm-panel');
  const cancelResultPanel = document.getElementById('cancel-result-panel');

  // Status DOM
  const statusForm = document.getElementById('status-form');
  const statusPnrEl = document.getElementById('status-pnr-input');
  const statusResult = document.getElementById('status-result-container');

  // Registers DOM
  const confirmedTrainFilter = document.getElementById('confirmed-train-filter');
  const confirmedSearch = document.getElementById('confirmed-search');
  const confirmedCountLabel = document.getElementById('confirmed-count-label');
  const confirmedTableWrap = document.getElementById('confirmed-table-container');

  const waitingTrainFilter = document.getElementById('waiting-train-filter');
  const waitingSearch = document.getElementById('waiting-search');
  const waitingCountLabel = document.getElementById('waiting-count-label');
  const waitingTableWrap = document.getElementById('waiting-table-container');

  const demoFillBtn = document.getElementById('demo-fill-btn');
  const demoResetBtn = document.getElementById('demo-reset-btn');

  function saveState() {
    try {
      window.localStorage.setItem(STORAGE_KEY, engine.serialize());
    } catch {
      // Ignore storage failures
    }
  }

  function populateSelects() {
    const stationOpts = [
      '<option value="ALL">All stations</option>',
      ...STATIONS.map((s) => `<option value="${s.code}">${s.name} (${s.code})</option>`),
    ].join('');
    searchFromEl.innerHTML = stationOpts;
    searchToEl.innerHTML = stationOpts;
    searchDateEl.value = journeyDate;
    bookDateEl.value = journeyDate;

    const trainOpts = TRAINS.map(
      (t) => `<option value="${t.id}">${t.number} ${t.name} (${t.fromCode} → ${t.toCode})</option>`
    ).join('');
    homeTrainSelect.innerHTML = trainOpts;
    bookTrainEl.innerHTML = trainOpts;

    const filterOpts = ['<option value="ALL">All trains</option>', trainOpts].join('');
    confirmedTrainFilter.innerHTML = filterOpts;
    waitingTrainFilter.innerHTML = filterOpts;
  }

  populateSelects();

  /* ---- Light / Dark Theme ---- */
  function setTheme(mode) {
    const dark = mode === 'dark';
    document.documentElement.setAttribute('data-theme', dark ? 'dark' : 'light');
    themeToggle?.setAttribute('aria-pressed', String(dark));
    if (themeLabel) themeLabel.textContent = dark ? 'Day Counter' : 'Night Dispatch';
    try {
      window.localStorage.setItem(THEME_KEY, dark ? 'dark' : 'light');
    } catch {
      // Ignore
    }
  }

  const savedTheme = window.localStorage.getItem(THEME_KEY);
  const sysDark = window.matchMedia && window.matchMedia('(prefers-color-scheme: dark)').matches;
  setTheme(savedTheme || (sysDark ? 'dark' : 'light'));

  themeToggle?.addEventListener('click', () => {
    setTheme(document.documentElement.getAttribute('data-theme') === 'dark' ? 'light' : 'dark');
  });

  /* ---- UI Feedback Helpers ---- */
  function toast(msg) {
    if (!toastRegion) return;
    const item = document.createElement('div');
    item.className = 'toast';
    item.textContent = msg;
    toastRegion.appendChild(item);
    window.setTimeout(() => item.remove(), 2600);
  }

  async function copyPnr(pnr, btn) {
    try {
      if (navigator.clipboard && navigator.clipboard.writeText) {
        await navigator.clipboard.writeText(pnr);
      } else {
        const tmp = document.createElement('textarea');
        tmp.value = pnr;
        tmp.setAttribute('readonly', '');
        tmp.style.position = 'absolute';
        tmp.style.left = '-9999px';
        document.body.appendChild(tmp);
        tmp.select();
        document.execCommand('copy');
        tmp.remove();
      }
      toast(`Copied ${pnr} to clipboard.`);
      if (btn) {
        const span = btn.querySelector('span') || btn;
        const old = span.textContent;
        span.textContent = 'Copied';
        window.setTimeout(() => {
          span.textContent = old;
        }, 1400);
      }
    } catch {
      toast(`PNR: ${pnr}`);
    }
  }

  function setError(input, errId, msg) {
    const el = document.getElementById(errId);
    if (!input || !el) return;
    if (msg) {
      input.setAttribute('aria-invalid', 'true');
      el.textContent = msg;
      el.hidden = false;
    } else {
      input.setAttribute('aria-invalid', 'false');
      el.textContent = '';
      el.hidden = true;
    }
  }

  function setNotice(el, type, msg) {
    if (!el) return;
    if (!msg) {
      el.hidden = true;
      el.textContent = '';
      el.className = 'notice';
      return;
    }
    el.className = `notice notice-${type}`;
    el.textContent = msg;
    el.hidden = false;
  }

  /* ---- Navigation ---- */
  function openMenu() {
    if (dispatchRail && menuToggle) {
      dispatchRail.classList.add('is-open');
      if (railBackdrop) railBackdrop.hidden = false;
      menuToggle.setAttribute('aria-expanded', 'true');
    }
  }

  function closeMenu() {
    if (dispatchRail && menuToggle) {
      dispatchRail.classList.remove('is-open');
      if (railBackdrop) railBackdrop.hidden = true;
      menuToggle.setAttribute('aria-expanded', 'false');
    }
  }

  function navigate(page, opts = {}) {
    const next = PAGES.has(page) ? page : 'home';
    currentPage = next;

    if (window.location.hash !== `#${next}`) {
      window.history.replaceState(null, '', `#${next}`);
    }

    views.forEach((v) => {
      v.hidden = v.dataset.page !== next;
    });

    navLinks.forEach((el) => {
      const isNav = el.classList.contains('rail-link');
      if (isNav && el.dataset.nav === next) el.setAttribute('aria-current', 'page');
      else el.removeAttribute('aria-current');
    });

    closeMenu();

    if (opts.trainId) {
      activeTrainId = opts.trainId;
      homeTrainSelect.value = activeTrainId;
      bookTrainEl.value = activeTrainId;
    }

    if (next === 'book') {
      bookTrainEl.value = activeTrainId;
      bookDateEl.value = journeyDate;
      if (opts.clearFeedback !== false) {
        setNotice(bookAlert, '', '');
        bookedTicketContainer.hidden = true;
        bookedTicketContainer.innerHTML = '';
      }
    }

    if (next === 'cancel' && opts.prefillPnr) {
      cancelPnrEl.value = opts.prefillPnr;
      setError(cancelPnrEl, 'cancel-pnr-error', '');
      setNotice(cancelAlert, '', '');
      cancelResultPanel.hidden = true;
      cancelResultPanel.innerHTML = '';
      openCancelVerification(opts.prefillPnr);
    }

    if (next === 'status' && opts.prefillPnr) {
      statusPnrEl.value = opts.prefillPnr;
      setError(statusPnrEl, 'status-pnr-error', '');
      runStatusCheck(opts.prefillPnr);
    }

    renderAll();
    if (opts.focusMain) {
      document.getElementById('main-content')?.focus({ preventScroll: true });
    }
    window.scrollTo({ top: 0, behavior: 'auto' });
  }

  /* ---- Render Home: Station Departure Board + Coach Chart ---- */
  function renderDepartureBoard() {
    const matches = engine.searchTrains(searchFrom, searchTo);

    if (searchFrom === 'ALL' && searchTo === 'ALL') {
      resultsMeta.textContent = `Showing all ${matches.length} scheduled express trains`;
    } else if (searchFrom !== 'ALL' && searchTo !== 'ALL' && searchFrom === searchTo) {
      resultsMeta.textContent = 'Departure and arrival stations are the same. Pick two different stations.';
    } else {
      const fName = searchFrom === 'ALL' ? 'Any station' : STATIONS.find((s) => s.code === searchFrom)?.name || searchFrom;
      const tName = searchTo === 'ALL' ? 'Any station' : STATIONS.find((s) => s.code === searchTo)?.name || searchTo;
      resultsMeta.textContent = `${matches.length} ${matches.length === 1 ? 'train' : 'trains'} running from ${fName} to ${tName}`;
    }

    if (matches.length === 0) {
      boardBody.innerHTML = `
        <div class="board-empty">
          <span>No direct train runs between those stations. Swap the stations or reset to see all scheduled trains.</span>
          <button type="button" class="board-btn board-btn-book" id="board-reset-search">Show All Trains</button>
        </div>
      `;
      document.getElementById('board-reset-search')?.addEventListener('click', () => {
        searchFrom = 'ALL';
        searchTo = 'ALL';
        searchFromEl.value = 'ALL';
        searchToEl.value = 'ALL';
        renderDepartureBoard();
      });
      return;
    }

    boardBody.innerHTML = `
      <table class="board-table">
        <thead>
          <tr>
            <th scope="col">TRAIN NO.</th>
            <th scope="col">SERVICE &amp; ROUTE</th>
            <th scope="col">DEP / ARR</th>
            <th scope="col">FARE</th>
            <th scope="col">AVAILABILITY</th>
            <th scope="col">COUNTER</th>
          </tr>
        </thead>
        <tbody>
          ${matches
            .map((t) => {
              const open = engine.availableSeats(t.id);
              const wlOpen = engine.availableWaiting(t.id);
              const wlUsed = engine.getPool(t.id).waiting.count;
              const isAct = t.id === activeTrainId;

              let statusHtml = '';
              if (open > 0) {
                statusHtml = `<span class="board-status-open">${open} OPEN</span>`;
              } else if (wlOpen > 0) {
                statusHtml = `<span class="board-status-wl">WAITLIST WL-${wlUsed + 1}</span>`;
              } else {
                statusHtml = `<span class="board-status-full">FULL (10/10 · 5/5)</span>`;
              }

              return `
              <tr class="${isAct ? 'is-active-train' : ''}">
                <td class="board-train-no">${escapeHtml(t.number)}</td>
                <td>
                  <strong>${escapeHtml(t.name)}</strong>
                  <div class="board-route-sub">${escapeHtml(t.fromName)} (${escapeHtml(t.fromCode)}) → ${escapeHtml(t.toName)} (${escapeHtml(t.toCode)}) · ${t.distanceKm} km</div>
                </td>
                <td class="mono">
                  ${escapeHtml(t.depart)} → ${escapeHtml(t.arrive)}
                  <div class="board-route-sub">${escapeHtml(t.duration)}</div>
                </td>
                <td class="mono">₹${t.fare}</td>
                <td>${statusHtml}</td>
                <td>
                  <div class="row-btns">
                    <button type="button" class="board-btn" data-select-train="${escapeHtml(t.id)}">
                      ${isAct ? 'Coach Shown' : 'Seat Chart'}
                    </button>
                    <button type="button" class="board-btn board-btn-book" data-book-train="${escapeHtml(t.id)}">
                      Book
                    </button>
                  </div>
                </td>
              </tr>
            `;
            })
            .join('')}
        </tbody>
      </table>
    `;
  }

  function renderCoachWorkspace() {
    const train = getTrain(activeTrainId);
    const pool = engine.getPool(train.id);
    const open = engine.availableSeats(train.id);
    const confirmed = pool.confirmed.count;
    const waiting = pool.waiting.count;
    const lowest = pool.confirmed.findLowestFreeSeat();

    homeTrainSelect.value = train.id;
    if (topTrainPill) topTrainPill.textContent = train.number;
    if (topRoutePill) {
      topRoutePill.textContent = `${train.fromName} (${train.fromCode}) → ${train.toName} (${train.toCode})`;
    }
    activeKicker.textContent = `${train.number} ${train.name}`;
    coachChartLabel.textContent = `Coach ${train.coach} · ${train.fromCode} → ${train.toCode}`;
    coachCarCode.textContent = `COACH ${train.coach} · #${train.number}`;

    kpiAvailable.textContent = String(open);
    kpiConfirmed.textContent = `${confirmed} / ${MAX_CONFIRMED_SEATS}`;
    kpiWaiting.textContent = `${waiting} / ${MAX_WAITING_LIST}`;

    if (lowest > 0) {
      kpiAvailableNote.textContent = `Next booking gets Seat ${padSeat(lowest)}`;
    } else if (waiting < MAX_WAITING_LIST) {
      kpiAvailableNote.textContent = `All 10 seats are taken. Join waiting list at WL-${waiting + 1}.`;
    } else {
      kpiAvailableNote.textContent = 'Train and waiting list are both full.';
    }

    kpiWaitingNote.textContent =
      waiting > 0
        ? `WL-1 (${pool.waiting.front.ticket.pnr}) is next in line for a seat.`
        : 'Nobody is waiting on this train yet.';

    const rows = [];
    for (let bay = 0; bay < 5; bay++) {
      const sLeft = bay * 2 + 1;
      const sRight = bay * 2 + 2;
      rows.push(`
        <div class="seat-pair-row">
          ${renderSeatButton(pool, sLeft, lowest)}
          <div class="seat-aisle" aria-hidden="true">${bay + 1}</div>
          ${renderSeatButton(pool, sRight, lowest)}
        </div>
      `);
    }
    coachSeatMap.innerHTML = rows.join('');

    if (coachTrainRail) {
      coachTrainRail.innerHTML = TRAINS.slice(0, 5)
        .map(
          (t) => `
          <button
            type="button"
            class="coach-rail-tab ${t.id === train.id ? 'is-active' : ''}"
            data-select-train="${escapeHtml(t.id)}"
            aria-pressed="${String(t.id === train.id)}"
            title="${escapeHtml(t.number)} ${escapeHtml(t.name)} (${escapeHtml(t.fromCode)} → ${escapeHtml(t.toCode)})"
          >
            ${escapeHtml(t.number)}
          </button>
        `
        )
        .join('');
    }

    renderSeatInspector(train, pool, selectedSeat, lowest);

    const wl = pool.waiting.toArray();
    if (wl.length === 0) {
      homeWaitingPreview.innerHTML = `
        <p class="clerk-note">
          Nobody is waiting on ${escapeHtml(train.number)} ${escapeHtml(train.name)} yet. Passengers join this queue once all 10 seats are taken.
        </p>
      `;
    } else {
      homeWaitingPreview.innerHTML = wl
        .map(
          (t) => `
          <div class="wl-mini-row">
            <div class="wl-mini-left">
              <span class="wl-pos">WL-${t.seatOrPos}</span>
              <span class="wl-name">${escapeHtml(t.name)}</span>
            </div>
            <button type="button" class="inline-link mono" data-goto-status="${escapeHtml(t.pnr)}">
              ${escapeHtml(t.pnr)}
            </button>
          </div>
        `
        )
        .join('');
    }
  }

  function renderSeatButton(pool, seatNo, lowest) {
    const ticket = pool.confirmed.findBySeat(seatNo);
    const isSel = seatNo === selectedSeat;
    const isNext = !ticket && seatNo === lowest;
    const cls = ['seat-tile'];
    if (ticket) cls.push('seat-taken');
    else if (isNext) cls.push('seat-next');
    if (isSel) cls.push('is-selected');

    const num = padSeat(seatNo);
    const sub = ticket ? ticket.pnr : isNext ? 'Next' : 'Free';
    const aria = ticket
      ? `Seat ${num}, Taken by ${ticket.name}, PNR ${ticket.pnr}`
      : `Seat ${num}, Available${isNext ? ', next seat to be issued' : ''}, ${berthSide(seatNo)}`;

    return `
      <button type="button" class="${cls.join(' ')}" data-seat-select="${seatNo}" aria-pressed="${String(isSel)}" aria-label="${escapeHtml(aria)}">
        <span class="seat-tile-num">${num}</span>
        <span class="seat-tile-sub">${escapeHtml(sub)}</span>
      </button>
    `;
  }

  function renderSeatInspector(train, pool, seatNo, lowest) {
    const ticket = pool.confirmed.findBySeat(seatNo);
    const num = padSeat(seatNo);
    inspectorBadge.textContent = `Seat ${num}`;

    if (ticket) {
      seatInspectorBody.innerHTML = `
        <dl class="detail-grid">
          <div>
            <dt>PNR</dt>
            <dd class="mono">${escapeHtml(ticket.pnr)}</dd>
          </div>
          <div>
            <dt>Status</dt>
            <dd><span class="status-label status-confirmed">Confirmed</span></dd>
          </div>
          <div>
            <dt>Passenger</dt>
            <dd>${escapeHtml(ticket.name)}</dd>
          </div>
          <div>
            <dt>Age / Gender</dt>
            <dd>${escapeHtml(ticket.age)} yrs · ${escapeHtml(genderText(ticket.gender))}</dd>
          </div>
        </dl>
        <div class="slip-actions">
          <button type="button" class="btn btn-outline btn-compact" data-copy-pnr="${escapeHtml(ticket.pnr)}">
            <span>Copy PNR</span>
          </button>
          <button type="button" class="btn btn-outline btn-compact" data-goto-status="${escapeHtml(ticket.pnr)}">
            View Stub
          </button>
          <button type="button" class="btn btn-outline btn-compact" data-goto-cancel="${escapeHtml(ticket.pnr)}">
            Cancel
          </button>
        </div>
      `;
    } else {
      seatInspectorBody.innerHTML = `
        <p class="clerk-note">
          <strong>Seat ${num} (${berthSide(seatNo)}) is free.</strong>
          ${
            seatNo === lowest
              ? 'This is the lowest free seat and will be assigned to the very next booking on this train.'
              : `Our counter assigns the lowest open seat first, so the next passenger will get Seat ${padSeat(lowest)}.`
          }
        </p>
        <div class="slip-actions">
          <button type="button" class="btn btn-signal btn-compact" data-book-train="${escapeHtml(train.id)}">
            Book on Train ${escapeHtml(train.number)}
          </button>
        </div>
      `;
    }
  }

  /* ---- Render Book Desk Live Slip ---- */
  function renderBookDesk() {
    const train = getTrain(bookTrainEl.value || activeTrainId);
    const pool = engine.getPool(train.id);
    const open = engine.availableSeats(train.id);
    const wlCount = pool.waiting.count;
    const lowest = pool.confirmed.findLowestFreeSeat();

    slipTrainNo.textContent = `#${train.number}`;
    slipRouteText.textContent = `${train.fromName} (${train.fromCode}) → ${train.toName} (${train.toCode})`;
    slipTimingText.textContent = `${train.depart} → ${train.arrive} · ${train.duration} · ${train.distanceKm} km`;
    slipOpenSeats.textContent = `${open} of ${MAX_CONFIRMED_SEATS}`;
    slipWlCount.textContent = `${wlCount} of ${MAX_WAITING_LIST}`;
    slipFare.textContent = `₹${train.fare}`;
    bookFareInline.textContent = `Fare: ₹${train.fare}`;

    if (lowest > 0) {
      slipNextSeat.textContent = `Seat ${padSeat(lowest)}`;
      slipClerkMsg.textContent = `Seat ${padSeat(lowest)} is open and will be issued as a confirmed ticket.`;
      bookGuidance.textContent = `${open} ${open === 1 ? 'seat is' : 'seats are'} open on ${train.number} ${train.name}. The next booking gets Seat ${padSeat(lowest)}.`;
      bookSubmitBtn.textContent = 'Issue Confirmed Ticket';
    } else if (wlCount < MAX_WAITING_LIST) {
      slipNextSeat.textContent = `WL-${wlCount + 1}`;
      slipClerkMsg.textContent = `All 10 seats are taken. You can still join the waiting list at WL-${wlCount + 1}.`;
      bookGuidance.textContent = `All seats on ${train.number} ${train.name} are taken. You can still join the waiting list at WL-${wlCount + 1}.`;
      bookSubmitBtn.textContent = `Join Waiting List (WL-${wlCount + 1})`;
    } else {
      slipNextSeat.textContent = 'Full';
      slipClerkMsg.textContent = 'All 10 seats and all 5 waiting slots on this train are taken. Choose another train from the dropdown.';
      bookGuidance.textContent = `All 10 seats and all 5 waiting slots on ${train.number} ${train.name} are taken. Pick another train or wait for a cancellation.`;
      bookSubmitBtn.textContent = 'Train & Waiting List Full';
    }
  }

  /* ---- Render Confirmed & Waiting Registers ---- */
  function renderConfirmedRegister() {
    const trainFilter = confirmedTrainFilter.value || 'ALL';
    const all = engine.listConfirmed(trainFilter);
    const q = (confirmedSearch.value || '').trim().toLowerCase();
    const rows = q
      ? all.filter((t) => {
          const tr = getTrain(t.trainId);
          return (
            t.name.toLowerCase().includes(q) ||
            t.pnr.toLowerCase().includes(q) ||
            tr.number.includes(q) ||
            tr.name.toLowerCase().includes(q)
          );
        })
      : all;

    confirmedCountLabel.textContent = q
      ? `Showing ${rows.length} of ${all.length} confirmed passengers.`
      : trainFilter === 'ALL'
        ? `${all.length} confirmed passengers across all scheduled trains.`
        : `${all.length} of ${MAX_CONFIRMED_SEATS} confirmed seats booked on Train ${trainFilter}.`;

    if (all.length === 0) {
      confirmedTableWrap.innerHTML = `
        <div class="empty-box">
          <p class="empty-title">No confirmed seats booked yet</p>
          <p class="empty-desc">
            All 10 seats in Coach A1 are open. Head to Book Ticket to issue Seat 01.
          </p>
          <a href="#book" class="btn btn-signal btn-compact" data-nav="book">Go to Book Ticket</a>
        </div>
      `;
      return;
    }

    if (rows.length === 0) {
      confirmedTableWrap.innerHTML = `
        <div class="empty-box">
          <p class="empty-title">No passenger matched "${escapeHtml(confirmedSearch.value)}"</p>
          <p class="empty-desc">Try searching by PNR (such as PNR1001) or clear the search box to see the full chart.</p>
          <button type="button" class="btn btn-outline btn-compact" id="clear-conf-q">Clear Search</button>
        </div>
      `;
      document.getElementById('clear-conf-q')?.addEventListener('click', () => {
        confirmedSearch.value = '';
        renderConfirmedRegister();
        confirmedSearch.focus();
      });
      return;
    }

    confirmedTableWrap.innerHTML = `
      <table class="ledger-table">
        <thead>
          <tr>
            <th scope="col">Seat</th>
            <th scope="col">PNR</th>
            <th scope="col">Passenger</th>
            <th scope="col">Age / Gender</th>
            <th scope="col">Train &amp; Route</th>
            <th scope="col">Status</th>
            <th scope="col">Actions</th>
          </tr>
        </thead>
        <tbody>
          ${rows
            .map((t) => {
              const tr = getTrain(t.trainId);
              return `
              <tr>
                <td class="mono"><strong>Seat ${padSeat(t.seatOrPos)}</strong></td>
                <td>
                  <span class="pnr-inline mono">
                    <span>${escapeHtml(t.pnr)}</span>
                    <button type="button" class="copy-tiny" data-copy-pnr="${escapeHtml(t.pnr)}" aria-label="Copy ${escapeHtml(t.pnr)}">Copy</button>
                  </span>
                </td>
                <td>${escapeHtml(t.name)}</td>
                <td>${escapeHtml(t.age)} yrs · ${escapeHtml(genderText(t.gender))}</td>
                <td>
                  <span class="mono">${escapeHtml(tr.number)}</span> ${escapeHtml(tr.name)}
                  <div class="meta-label">${escapeHtml(tr.fromCode)} → ${escapeHtml(tr.toCode)}</div>
                </td>
                <td><span class="status-label status-confirmed">Confirmed</span></td>
                <td>
                  <div class="row-btns">
                    <button type="button" class="btn btn-outline btn-compact" data-goto-status="${escapeHtml(t.pnr)}">Stub</button>
                    <button type="button" class="btn btn-outline btn-compact" data-goto-cancel="${escapeHtml(t.pnr)}">Cancel</button>
                  </div>
                </td>
              </tr>
            `;
            })
            .join('')}
        </tbody>
      </table>
    `;
  }

  function renderWaitingRegister() {
    const trainFilter = waitingTrainFilter.value || 'ALL';
    const all = engine.listWaiting(trainFilter);
    const q = (waitingSearch.value || '').trim().toLowerCase();
    const rows = q
      ? all.filter((t) => {
          const tr = getTrain(t.trainId);
          return (
            t.name.toLowerCase().includes(q) ||
            t.pnr.toLowerCase().includes(q) ||
            tr.number.includes(q) ||
            tr.name.toLowerCase().includes(q)
          );
        })
      : all;

    waitingCountLabel.textContent = q
      ? `Showing ${rows.length} of ${all.length} waiting passengers.`
      : trainFilter === 'ALL'
        ? `${all.length} waiting passengers across all trains. WL-1 moves into the first seat that opens.`
        : `${all.length} of ${MAX_WAITING_LIST} waiting slots filled on Train ${trainFilter}.`;

    if (all.length === 0) {
      waitingTableWrap.innerHTML = `
        <div class="empty-box">
          <p class="empty-title">Waiting list is empty</p>
          <p class="empty-desc">
            Nobody is waiting right now. Passengers only join the waiting queue after all 10 confirmed seats on a train are taken.
          </p>
          <a href="#book" class="btn btn-signal btn-compact" data-nav="book">Go to Book Ticket</a>
        </div>
      `;
      return;
    }

    if (rows.length === 0) {
      waitingTableWrap.innerHTML = `
        <div class="empty-box">
          <p class="empty-title">No waiting passenger matched "${escapeHtml(waitingSearch.value)}"</p>
          <p class="empty-desc">Check the spelling or clear the search box to view the whole queue.</p>
          <button type="button" class="btn btn-outline btn-compact" id="clear-wl-q">Clear Search</button>
        </div>
      `;
      document.getElementById('clear-wl-q')?.addEventListener('click', () => {
        waitingSearch.value = '';
        renderWaitingRegister();
        waitingSearch.focus();
      });
      return;
    }

    waitingTableWrap.innerHTML = `
      <table class="ledger-table">
        <thead>
          <tr>
            <th scope="col">Queue Position</th>
            <th scope="col">PNR</th>
            <th scope="col">Passenger</th>
            <th scope="col">Age / Gender</th>
            <th scope="col">Train &amp; Route</th>
            <th scope="col">Status</th>
            <th scope="col">Actions</th>
          </tr>
        </thead>
        <tbody>
          ${rows
            .map((t) => {
              const tr = getTrain(t.trainId);
              return `
              <tr>
                <td class="mono">
                  <strong>WL-${t.seatOrPos}</strong>${t.seatOrPos === 1 ? ' <span class="meta-label">(Next for seat)</span>' : ''}
                </td>
                <td>
                  <span class="pnr-inline mono">
                    <span>${escapeHtml(t.pnr)}</span>
                    <button type="button" class="copy-tiny" data-copy-pnr="${escapeHtml(t.pnr)}" aria-label="Copy ${escapeHtml(t.pnr)}">Copy</button>
                  </span>
                </td>
                <td>${escapeHtml(t.name)}</td>
                <td>${escapeHtml(t.age)} yrs · ${escapeHtml(genderText(t.gender))}</td>
                <td>
                  <span class="mono">${escapeHtml(tr.number)}</span> ${escapeHtml(tr.name)}
                  <div class="meta-label">${escapeHtml(tr.fromCode)} → ${escapeHtml(tr.toCode)}</div>
                </td>
                <td><span class="status-label status-waiting">Waiting</span></td>
                <td>
                  <div class="row-btns">
                    <button type="button" class="btn btn-outline btn-compact" data-goto-status="${escapeHtml(t.pnr)}">Stub</button>
                    <button type="button" class="btn btn-outline btn-compact" data-goto-cancel="${escapeHtml(t.pnr)}">Cancel</button>
                  </div>
                </td>
              </tr>
            `;
            })
            .join('')}
        </tbody>
      </table>
    `;
  }

  function renderAll() {
    renderDepartureBoard();
    renderCoachWorkspace();
    renderBookDesk();
    renderConfirmedRegister();
    renderWaitingRegister();
  }

  /* ---- Event Handlers ---- */
  stationForm?.addEventListener('submit', (e) => {
    e.preventDefault();
    searchFrom = searchFromEl.value;
    searchTo = searchToEl.value;
    if (searchDateEl.value) {
      journeyDate = searchDateEl.value;
      bookDateEl.value = journeyDate;
    }
    const matches = engine.searchTrains(searchFrom, searchTo);
    if (matches.length > 0 && !matches.some((t) => t.id === activeTrainId)) {
      activeTrainId = matches[0].id;
    }
    renderAll();
  });

  swapBtn?.addEventListener('click', () => {
    const tmp = searchFromEl.value;
    searchFromEl.value = searchToEl.value;
    searchToEl.value = tmp;
    searchFrom = searchFromEl.value;
    searchTo = searchToEl.value;
    const matches = engine.searchTrains(searchFrom, searchTo);
    if (matches.length > 0) activeTrainId = matches[0].id;
    renderAll();
  });

  homeTrainSelect?.addEventListener('change', () => {
    activeTrainId = homeTrainSelect.value;
    selectedSeat = 1;
    renderAll();
  });

  bookTrainEl?.addEventListener('change', () => {
    activeTrainId = bookTrainEl.value;
    renderBookDesk();
  });

  bookDateEl?.addEventListener('change', () => {
    if (bookDateEl.value) {
      journeyDate = bookDateEl.value;
      searchDateEl.value = journeyDate;
    }
    setError(bookDateEl, 'book-date-error', '');
  });

  /* Booking Form Submit (Disabled While Issuing to Prevent Double Booking) */
  bookForm?.addEventListener('submit', (e) => {
    e.preventDefault();
    if (isBusy) return;

    setNotice(bookAlert, '', '');
    setError(bookNameEl, 'book-name-error', '');
    setError(bookAgeEl, 'book-age-error', '');
    setError(bookGenderEl, 'book-gender-error', '');
    setError(bookDateEl, 'book-date-error', '');

    const nameCheck = ReservationEngine.validateName(bookNameEl.value);
    const ageCheck = ReservationEngine.validateAge(bookAgeEl.value);
    const genderCheck = ReservationEngine.validateGender(bookGenderEl.value);
    const dateOk = /^\d{4}-\d{2}-\d{2}$/.test(bookDateEl.value);

    if (!nameCheck.ok || !ageCheck.ok || !genderCheck.ok || !dateOk) {
      if (!dateOk) setError(bookDateEl, 'book-date-error', 'Pick a valid journey date.');
      if (!nameCheck.ok) setError(bookNameEl, 'book-name-error', nameCheck.error);
      if (!ageCheck.ok) setError(bookAgeEl, 'book-age-error', ageCheck.error);
      if (!genderCheck.ok) setError(bookGenderEl, 'book-gender-error', genderCheck.error);

      if (!dateOk) bookDateEl.focus();
      else if (!nameCheck.ok) bookNameEl.focus();
      else if (!ageCheck.ok) bookAgeEl.focus();
      else bookGenderEl.focus();
      return;
    }

    const chosenTrain = bookTrainEl.value || activeTrainId;
    const chosenDate = bookDateEl.value;

    isBusy = true;
    bookSubmitBtn.disabled = true;
    bookSubmitBtn.textContent = 'Issuing ticket...';

    window.setTimeout(() => {
      const res = engine.bookTicket(
        chosenTrain,
        bookNameEl.value,
        bookAgeEl.value,
        bookGenderEl.value,
        chosenDate
      );

      isBusy = false;
      bookSubmitBtn.disabled = false;

      if (!res.ok) {
        renderBookDesk();
        if (res.code === 'FULL') {
          setNotice(bookAlert, 'error', res.message);
          bookedTicketContainer.hidden = true;
          bookedTicketContainer.innerHTML = '';
        }
        return;
      }

      saveState();
      activeTrainId = res.ticket.trainId;
      if (res.ticket.status === 'CONFIRMED') selectedSeat = res.ticket.seatOrPos;

      bookNameEl.value = '';
      bookAgeEl.value = '';
      bookGenderEl.value = '';

      if (res.code === 'CONFIRMED') {
        setNotice(
          bookAlert,
          'success',
          `Ticket issued. ${res.ticket.name} has Seat ${padSeat(res.ticket.seatOrPos)} under PNR ${res.ticket.pnr}.`
        );
      } else {
        setNotice(
          bookAlert,
          'waiting',
          `All 10 seats are taken. ${res.ticket.name} has been added to the waiting list at WL-${res.ticket.seatOrPos} (${res.ticket.pnr}).`
        );
      }

      bookedTicketContainer.innerHTML = renderTicketStub(res.ticket, { showActions: true });
      bookedTicketContainer.hidden = false;
      renderAll();
      toast(`Ticket stub printed: ${res.ticket.pnr}`);
    }, 220);
  });

  bookNameEl?.addEventListener('input', () => setError(bookNameEl, 'book-name-error', ''));
  bookAgeEl?.addEventListener('input', () => setError(bookAgeEl, 'book-age-error', ''));
  bookGenderEl?.addEventListener('change', () => setError(bookGenderEl, 'book-gender-error', ''));
  cancelPnrEl?.addEventListener('input', () => setError(cancelPnrEl, 'cancel-pnr-error', ''));
  statusPnrEl?.addEventListener('input', () => setError(statusPnrEl, 'status-pnr-error', ''));

  /* Two-Step Cancellation Verification */
  function openCancelVerification(rawPnr) {
    pendingCancelPnr = null;
    cancelConfirmPanel.hidden = true;
    cancelConfirmPanel.innerHTML = '';

    const check = ReservationEngine.normalizePnr(rawPnr);
    if (!check.ok) {
      setError(cancelPnrEl, 'cancel-pnr-error', check.error);
      cancelPnrEl.focus();
      return;
    }

    const ticket = engine.findByPnr(check.value);
    if (!ticket) {
      setError(
        cancelPnrEl,
        'cancel-pnr-error',
        `We could not find ${check.value} in our records. Check the PNR on the ticket stub or browse the Confirmed and Waiting lists.`
      );
      cancelPnrEl.focus();
      return;
    }

    const train = getTrain(ticket.trainId);
    const pool = engine.getPool(train.id);
    const firstWaiting = pool.waiting.front ? pool.waiting.front.ticket : null;
    pendingCancelPnr = ticket.pnr;

    let impactText = '';
    if (ticket.status === 'CONFIRMED') {
      if (firstWaiting) {
        impactText = `Seat ${padSeat(ticket.seatOrPos)} on ${train.number} ${train.name} will open up. ${firstWaiting.name} (${firstWaiting.pnr}) is first in the waiting queue and will move straight into Seat ${padSeat(ticket.seatOrPos)}.`;
      } else {
        impactText = `Seat ${padSeat(ticket.seatOrPos)} on ${train.number} ${train.name} will become open for the next passenger.`;
      }
    } else {
      impactText = `${ticket.name} (${ticket.pnr}) will be removed from WL-${ticket.seatOrPos}, and anyone behind them in the queue will move up by one spot.`;
    }

    cancelConfirmPanel.innerHTML = `
      <div class="panel-top verify-panel-top">
        <h2 class="panel-heading">Double-Check Before Cancelling</h2>
        <span class="status-label ${ticket.status === 'CONFIRMED' ? 'status-confirmed' : 'status-waiting'}">
          ${ticket.status === 'CONFIRMED' ? `Confirmed · Seat ${padSeat(ticket.seatOrPos)}` : `Waiting · WL-${ticket.seatOrPos}`}
        </span>
      </div>

      <dl class="detail-grid">
        <div>
          <dt>PNR Number</dt>
          <dd class="mono">${escapeHtml(ticket.pnr)}</dd>
        </div>
        <div>
          <dt>Train &amp; Route</dt>
          <dd>${escapeHtml(train.number)} ${escapeHtml(train.name)} (${escapeHtml(train.fromCode)} → ${escapeHtml(train.toCode)})</dd>
        </div>
        <div>
          <dt>Passenger</dt>
          <dd>${escapeHtml(ticket.name)}</dd>
        </div>
        <div>
          <dt>Age / Gender</dt>
          <dd>${escapeHtml(ticket.age)} yrs · ${escapeHtml(genderText(ticket.gender))}</dd>
        </div>
      </dl>

      <div class="verify-impact">${escapeHtml(impactText)}</div>

      <div class="verify-actions">
        <button type="button" id="confirm-cancel-btn" class="btn btn-danger">
          Yes, Cancel This Ticket
        </button>
        <button type="button" id="keep-ticket-btn" class="btn btn-outline">
          Keep Ticket
        </button>
      </div>
    `;
    cancelConfirmPanel.hidden = false;

    const confirmBtn = document.getElementById('confirm-cancel-btn');
    const keepBtn = document.getElementById('keep-ticket-btn');

    keepBtn?.addEventListener('click', () => {
      pendingCancelPnr = null;
      cancelConfirmPanel.hidden = true;
      cancelConfirmPanel.innerHTML = '';
      toast('Nothing changed. The ticket is still active.');
    });

    confirmBtn?.addEventListener('click', () => {
      if (isBusy || !pendingCancelPnr) return;
      isBusy = true;
      confirmBtn.disabled = true;
      confirmBtn.textContent = 'Cancelling...';
      if (keepBtn) keepBtn.disabled = true;

      const pnrToCancel = pendingCancelPnr;
      window.setTimeout(() => {
        const res = engine.cancelTicket(pnrToCancel);
        isBusy = false;
        pendingCancelPnr = null;
        cancelConfirmPanel.hidden = true;
        cancelConfirmPanel.innerHTML = '';

        if (!res.ok) {
          setNotice(cancelAlert, 'error', res.message);
          return;
        }

        saveState();
        cancelPnrEl.value = '';
        activeTrainId = res.trainId;

        if (res.code === 'CANCELLED_CONFIRMED') {
          if (res.promoted) {
            selectedSeat = res.promoted.seatOrPos;
            setNotice(
              cancelAlert,
              'success',
              `Cancelled ${res.cancelled.pnr} (Seat ${padSeat(res.cancelled.seatOrPos)}). ${res.promoted.name} (${res.promoted.pnr}) moved off the waiting list straight into Seat ${padSeat(res.promoted.seatOrPos)}.`
            );
            cancelResultPanel.innerHTML = renderTicketStub(res.promoted, {
              heading: 'AUTO-PROMOTED CONFIRMED TICKET STUB',
              showActions: true,
            });
            cancelResultPanel.hidden = false;
          } else {
            setNotice(
              cancelAlert,
              'success',
              `Cancelled ${res.cancelled.pnr}. Seat ${padSeat(res.cancelled.seatOrPos)} is now free for the next booking.`
            );
            cancelResultPanel.hidden = true;
            cancelResultPanel.innerHTML = '';
          }
        } else {
          setNotice(
            cancelAlert,
            'success',
            `Cancelled waiting ticket ${res.cancelled.pnr} (was WL-${res.cancelled.seatOrPos}). Remaining waiting positions have moved up.`
          );
          cancelResultPanel.hidden = true;
          cancelResultPanel.innerHTML = '';
        }

        renderAll();
        toast(`Cancelled ${res.cancelled.pnr}`);
      }, 220);
    });
  }

  cancelLookupForm?.addEventListener('submit', (e) => {
    e.preventDefault();
    if (isBusy) return;
    setNotice(cancelAlert, '', '');
    cancelResultPanel.hidden = true;
    cancelResultPanel.innerHTML = '';
    setError(cancelPnrEl, 'cancel-pnr-error', '');
    cancelLookupBtn.disabled = true;
    openCancelVerification(cancelPnrEl.value);
    cancelLookupBtn.disabled = false;
  });

  /* PNR Inquiry */
  function runStatusCheck(rawPnr) {
    setError(statusPnrEl, 'status-pnr-error', '');
    const check = ReservationEngine.normalizePnr(rawPnr);
    if (!check.ok) {
      setError(statusPnrEl, 'status-pnr-error', check.error);
      statusResult.innerHTML = '';
      statusPnrEl.focus();
      return;
    }

    const ticket = engine.findByPnr(check.value);
    if (!ticket) {
      statusResult.innerHTML = `
        <div class="paper-panel empty-box" role="status">
          <p class="empty-title">No record found for ${escapeHtml(check.value)}</p>
          <p class="empty-desc">
            Check the PNR printed on the ticket stub, or browse the Confirmed Chart and Waiting Register to find the passenger.
          </p>
          <div class="row-btns">
            <a href="#confirmed" class="btn btn-outline btn-compact" data-nav="confirmed">Confirmed List</a>
            <a href="#waiting" class="btn btn-outline btn-compact" data-nav="waiting">Waiting List</a>
          </div>
        </div>
      `;
      return;
    }

    statusResult.innerHTML = renderTicketStub(ticket, { showActions: true });
  }

  statusForm?.addEventListener('submit', (e) => {
    e.preventDefault();
    runStatusCheck(statusPnrEl.value);
  });

  confirmedSearch?.addEventListener('input', renderConfirmedRegister);
  confirmedTrainFilter?.addEventListener('change', renderConfirmedRegister);
  waitingSearch?.addEventListener('input', renderWaitingRegister);
  waitingTrainFilter?.addEventListener('change', renderWaitingRegister);

  menuToggle?.addEventListener('click', () => {
    if (dispatchRail?.classList.contains('is-open')) closeMenu();
    else openMenu();
  });

  railCloseBtn?.addEventListener('click', closeMenu);
  railBackdrop?.addEventListener('click', closeMenu);
  document.addEventListener('keydown', (e) => {
    if (e.key === 'Escape' && dispatchRail?.classList.contains('is-open')) {
      closeMenu();
      menuToggle?.focus();
    }
  });

  quickPnrForm?.addEventListener('submit', (e) => {
    e.preventDefault();
    const val = (quickPnrInput?.value || '').trim().toUpperCase();
    if (!val) {
      toast('Enter a PNR number such as PNR1001 to look up a ticket.');
      quickPnrInput?.focus();
      return;
    }
    if (quickPnrInput) quickPnrInput.value = '';
    navigate('status', { prefillPnr: val, focusMain: true });
  });

  demoFillBtn?.addEventListener('click', () => {
    const tr = getTrain(activeTrainId);
    engine.fillTrainWithWaiting(tr.id);
    saveState();
    selectedSeat = 1;
    pendingCancelPnr = null;
    cancelConfirmPanel.hidden = true;
    cancelResultPanel.hidden = true;
    renderAll();
    toast(`Filled ${tr.number} ${tr.name} with 10 seats and 3 waiting passengers.`);
  });

  demoResetBtn?.addEventListener('click', () => {
    engine.clearAll();
    saveState();
    selectedSeat = 1;
    pendingCancelPnr = null;
    cancelConfirmPanel.hidden = true;
    cancelResultPanel.hidden = true;
    statusResult.innerHTML = '';
    setNotice(bookAlert, '', '');
    setNotice(cancelAlert, '', '');
    bookedTicketContainer.hidden = true;
    bookedTicketContainer.innerHTML = '';
    renderAll();
    toast('All reservation records cleared.');
  });

  /* Delegated Actions */
  document.addEventListener('click', (e) => {
    const target = e.target instanceof Element ? e.target : null;
    if (!target) return;

    const quick = target.closest('[data-quick-route]');
    if (quick) {
      const [from, to] = (quick.getAttribute('data-quick-route') || 'ALL:ALL').split(':');
      searchFrom = from;
      searchTo = to;
      searchFromEl.value = from;
      searchToEl.value = to;
      const matches = engine.searchTrains(from, to);
      if (matches.length > 0) activeTrainId = matches[0].id;
      renderAll();
      return;
    }

    const selectTr = target.closest('[data-select-train]');
    if (selectTr) {
      activeTrainId = selectTr.getAttribute('data-select-train') || TRAINS[0].id;
      selectedSeat = 1;
      renderAll();
      document.getElementById('coach-section-heading')?.scrollIntoView({ behavior: 'smooth', block: 'start' });
      return;
    }

    const bookTr = target.closest('[data-book-train]');
    if (bookTr) {
      navigate('book', { trainId: bookTr.getAttribute('data-book-train') || activeTrainId, focusMain: true });
      return;
    }

    const copyEl = target.closest('[data-copy-pnr]');
    if (copyEl) {
      copyPnr(copyEl.getAttribute('data-copy-pnr') || '', copyEl);
      return;
    }

    const seatEl = target.closest('[data-seat-select]');
    if (seatEl) {
      selectedSeat = Number.parseInt(seatEl.getAttribute('data-seat-select') || '1', 10);
      renderCoachWorkspace();
      return;
    }

    const gotoCancel = target.closest('[data-goto-cancel]');
    if (gotoCancel) {
      navigate('cancel', { prefillPnr: gotoCancel.getAttribute('data-goto-cancel'), focusMain: true });
      return;
    }

    const gotoStatus = target.closest('[data-goto-status]');
    if (gotoStatus) {
      navigate('status', { prefillPnr: gotoStatus.getAttribute('data-goto-status'), focusMain: true });
      return;
    }

    const navEl = target.closest('[data-nav]');
    if (navEl) {
      e.preventDefault();
      navigate(navEl.getAttribute('data-nav') || 'home');
    }
  });

  window.addEventListener('hashchange', () => {
    const p = window.location.hash.replace(/^#/, '');
    if (PAGES.has(p) && p !== currentPage) navigate(p);
  });

  const initial = window.location.hash.replace(/^#/, '');
  navigate(PAGES.has(initial) ? initial : 'home');
}

if (typeof document !== 'undefined') {
  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', initCounter);
  } else {
    initCounter();
  }
}
