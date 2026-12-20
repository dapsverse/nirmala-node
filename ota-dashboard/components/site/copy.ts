/* The words on the landing page, in English and Bahasa Indonesia. Edit the text here; the layout is in Landing.tsx. */

export type Lang = "en" | "id";
export const LANG_KEY = "nirmala-lang";    // the language chosen with the EN / ID switch

interface Card { tag: string; name: string; text: string; points: string[] }
interface Step { image: string; title: string; text: string }

export interface Copy {
  meta: { title: string; description: string };
  nav: { skip: string; flasher: string; login: string; dashboard: string; language: string; home: string };
  hero: { eyebrow: string; title: string; accent: string; lead: string; flash: string; login: string; demo: string; note: string; alt: string };
  parts: { title: string; lead: string; cards: [Card, Card, Card] };
  flow: { title: string; lead: string; steps: Step[] };
  install: { eyebrow: string; title: string; lead: string; points: string[]; cta: string; hint: string; alt: string };
  admin: { eyebrow: string; title: string; lead: string; points: string[]; login: string; demo: string; alt: string };
  footer: { line: string; source: string };
}

export const COPY: Record<Lang, Copy> = {
  en: {
    meta: {
      title: "Nirmala node: self-service laundry kiosk",
      description: "Nirmala node is a touch-screen kiosk and relay controller that runs a washer and a dryer. Customers pick a program and pay with QRIS. Flash, test and update every node from your browser.",
    },
    nav: { skip: "Skip to the content", flasher: "Flasher & tester", login: "Admin login", dashboard: "Dashboard", language: "Language", home: "Nirmala node, home" },
    hero: {
      eyebrow: "Self-service laundry",
      title: "Wash. Pay.",
      accent: "Done.",
      lead: "Nirmala node is the touch-screen kiosk and relay controller that run a washer and a dryer on their own. Customers pick a program and pay with QRIS. You flash, test and update every node from your browser.",
      flash: "Flash a device",
      login: "Admin login",
      demo: "Try the demo",
      note: "Flashing needs Chrome or Edge on a computer. The demo uses sample data and runs in any browser.",
      alt: "The kiosk's welcome screen with a touch-to-start button",
    },
    parts: {
      title: "One node, three parts",
      lead: "A Nirmala node is a kiosk on the front of the machine, a small controller behind it, and a dashboard in your browser.",
      cards: [
        {
          tag: "ESP32 · 3.5″ touch screen",
          name: "The kiosk",
          text: "Customers choose Wash or Dry, pick a program and scan a QRIS code. A progress screen follows the cycle until it is done.",
          points: ["Two languages on the same screen", "Admin settings behind a 6-digit PIN", "Updates itself over the air and rolls back if it fails", "RGB status light"],
        },
        {
          tag: "Arduino Pro Mini",
          name: "The relay controller",
          text: "Switches four relays, two for the washer and two for the dryer, and reads two power meters. It talks to the kiosk over a serial link that checks every message.",
          points: ["Opens every relay by itself if the kiosk goes quiet for 3 seconds", "Every “on” has a time limit", "8 MHz or 16 MHz boards", "Each relay can be tested from the browser"],
        },
        {
          tag: "Self-hosted OTA",
          name: "The dashboard",
          text: "See which nodes are online, what firmware they run and what they did last. Send a release to the nodes you choose; nothing is ever broadcast.",
          points: ["Health, activity and Wi-Fi for every node", "Installs in a night window (01:00 to 05:00), when the machine is idle", "Code editor and PlatformIO build in the browser", "Live kiosk preview"],
        },
      ],
    },
    flow: {
      title: "From the first tap to clean laundry",
      lead: "This is what a customer sees on the kiosk.",
      steps: [
        { image: "idle", title: "Touch to start", text: "The kiosk waits with an animated welcome screen." },
        { image: "service", title: "Wash or dry", text: "Prices are shown before anything is chosen." },
        { image: "cycle-wash", title: "Pick a program", text: "Each program shows its price and its time." },
        { image: "pay", title: "Pay with QRIS", text: "A QR code with a five-minute timer." },
        { image: "run-wash", title: "The machine runs", text: "A progress screen counts down the minutes." },
        { image: "done", title: "Done", text: "The customer is told when to collect the laundry." },
      ],
    },
    install: {
      eyebrow: "For installers",
      title: "Flash and test from the browser",
      lead: "Write the firmware of the kiosk and the relay controller over USB, put the kiosk's settings on it, and switch every relay to check the wiring. Nothing to install, nothing uploaded.",
      points: [
        "Kiosk: ESP32 over USB. Wi-Fi, machine ID, server, PIN and screen settings go over the same cable",
        "Relay controller: Pro Mini through a USB-serial adapter, 8 or 16 MHz",
        "Relay tester: press a relay to close it, “All off” to open everything",
        "Works in Chrome or Edge on a computer",
      ],
      cta: "Open the flasher & tester",
      hint: "Switch off the washer and dryer before you flash.",
      alt: "The flasher page: kiosk settings and the install button on the left, the relay controller and relay tester on the right",
    },
    admin: {
      eyebrow: "For owners",
      title: "Watch the whole fleet",
      lead: "Sign in with the admin password to manage nodes and releases. Or open the demo: sample nodes, a code editor and a clickable kiosk, with nothing sent to a server.",
      points: ["Nodes: status, firmware version and activity", "Releases: upload, assign to chosen nodes, install overnight", "Device: wiring diagram, kiosk preview, code editor"],
      login: "Admin login",
      demo: "Try the demo",
      alt: "The dashboard's Nodes tab with sample nodes, their status, firmware and activity",
    },
    footer: { line: "Nirmala node: laundry kiosk, relay controller and fleet dashboard.", source: "Source on GitHub" },
  },

  id: {
    meta: {
      title: "Nirmala node: kios laundry swalayan",
      description: "Nirmala node adalah kios layar sentuh dan pengendali relay yang menjalankan mesin cuci dan pengering. Pelanggan memilih program dan membayar dengan QRIS. Pasang firmware, uji, dan perbarui setiap node dari browser.",
    },
    nav: { skip: "Lewati ke konten", flasher: "Flasher & tester", login: "Masuk admin", dashboard: "Dashboard", language: "Bahasa", home: "Nirmala node, beranda" },
    hero: {
      eyebrow: "Laundry swalayan",
      title: "Cuci. Bayar.",
      accent: "Beres.",
      lead: "Nirmala node adalah kios layar sentuh dan pengendali relay yang menjalankan mesin cuci dan pengering secara mandiri. Pelanggan memilih program dan membayar dengan QRIS. Anda memasang firmware, menguji, dan memperbarui setiap node dari browser.",
      flash: "Pasang firmware",
      login: "Masuk admin",
      demo: "Coba demo",
      note: "Memasang firmware butuh Chrome atau Edge di komputer. Demo memakai data contoh dan jalan di browser apa pun.",
      alt: "Layar sambutan kios dengan tombol sentuh untuk mulai",
    },
    parts: {
      title: "Satu node, tiga bagian",
      lead: "Node Nirmala terdiri dari kios di depan mesin, pengendali kecil di belakangnya, dan dashboard di browser Anda.",
      cards: [
        {
          tag: "ESP32 · layar sentuh 3,5″",
          name: "Kios",
          text: "Pelanggan memilih Cuci atau Keringkan, memilih program, lalu memindai kode QRIS. Layar kemajuan mengikuti siklus sampai selesai.",
          points: ["Dua bahasa di layar yang sama", "Pengaturan admin dengan PIN 6 digit", "Memperbarui diri lewat internet dan kembali ke versi lama jika gagal", "Lampu status RGB"],
        },
        {
          tag: "Arduino Pro Mini",
          name: "Pengendali relay",
          text: "Mengendalikan empat relay, dua untuk mesin cuci dan dua untuk pengering, dan membaca dua meter daya. Berkomunikasi dengan kios lewat jalur serial yang memeriksa setiap pesan.",
          points: ["Semua relay mati sendiri jika kios diam selama 3 detik", "Setiap “nyala” punya batas waktu", "Papan 8 MHz atau 16 MHz", "Setiap relay bisa diuji dari browser"],
        },
        {
          tag: "OTA di server sendiri",
          name: "Dashboard",
          text: "Lihat node mana yang online, firmware apa yang dipakai, dan apa yang terakhir dilakukan. Kirim rilis hanya ke node yang Anda pilih; tidak pernah ke semua sekaligus.",
          points: ["Kesehatan, aktivitas, dan Wi-Fi setiap node", "Dipasang malam hari (pukul 01.00 sampai 05.00) saat mesin menganggur", "Editor kode dan build PlatformIO di browser", "Pratinjau kios langsung"],
        },
      ],
    },
    flow: {
      title: "Dari sentuhan pertama sampai cucian bersih",
      lead: "Beginilah yang dilihat pelanggan di kios.",
      steps: [
        { image: "idle", title: "Sentuh untuk mulai", text: "Kios menunggu dengan layar sambutan beranimasi." },
        { image: "service", title: "Cuci atau keringkan", text: "Harga tampil sebelum memilih apa pun." },
        { image: "cycle-wash", title: "Pilih program", text: "Setiap program menampilkan harga dan lamanya." },
        { image: "pay", title: "Bayar dengan QRIS", text: "Kode QR dengan batas waktu lima menit." },
        { image: "run-wash", title: "Mesin berjalan", text: "Layar kemajuan menghitung mundur menitnya." },
        { image: "done", title: "Beres", text: "Pelanggan diberi tahu kapan cucian bisa diambil." },
      ],
    },
    install: {
      eyebrow: "Untuk teknisi",
      title: "Pasang dan uji dari browser",
      lead: "Pasang firmware kios dan pengendali relay lewat USB, isi pengaturan kios, dan nyalakan tiap relay untuk memeriksa kabel. Tidak ada yang perlu dipasang, tidak ada yang diunggah.",
      points: [
        "Kios: ESP32 lewat USB. Wi-Fi, ID mesin, server, PIN, dan pengaturan layar ikut dikirim lewat kabel yang sama",
        "Pengendali relay: Pro Mini lewat adaptor USB-serial, 8 atau 16 MHz",
        "Penguji relay: tekan relay untuk menutupnya, “All off” untuk membuka semuanya",
        "Jalan di Chrome atau Edge di komputer",
      ],
      cta: "Buka flasher & tester",
      hint: "Matikan mesin cuci dan pengering sebelum memasang firmware.",
      alt: "Halaman flasher: pengaturan kios dan tombol pasang di kiri, pengendali relay dan penguji relay di kanan",
    },
    admin: {
      eyebrow: "Untuk pemilik",
      title: "Pantau seluruh armada",
      lead: "Masuk dengan kata sandi admin untuk mengelola node dan rilis. Atau buka demo: node contoh, editor kode, dan kios yang bisa disentuh, tanpa mengirim apa pun ke server.",
      points: ["Nodes: status, versi firmware, dan aktivitas", "Releases: unggah, tetapkan ke node pilihan, pasang semalam", "Device: diagram kabel, pratinjau kios, editor kode"],
      login: "Masuk admin",
      demo: "Coba demo",
      alt: "Tab Nodes di dashboard dengan node contoh, status, firmware, dan aktivitasnya",
    },
    footer: { line: "Nirmala node: kios laundry, pengendali relay, dan dashboard armada.", source: "Kode sumber di GitHub" },
  },
};
