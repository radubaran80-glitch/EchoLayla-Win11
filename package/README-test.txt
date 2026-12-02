Echo Layla 3G / Windows 11 - pachet experimental 0.1.0.0
=======================================================

Acesta este un driver nou, in dezvoltare. Nu este driver oficial Echo si nu
este certificat WHQL. Compilarea si verificarea pachetului nu dovedesc inca
functionarea audio sau corectarea distorsiunii cu adaptorul ASM1083.

Hardware acceptat de INF:
  PCI\VEN_1057&DEV_3410&SUBSYS_0100ECC0
Windows acceptat: x64, Windows 11 (build 22000 sau mai nou).
Serviciu: EchoLaylaW11. Fisier kernel: EchoLayla.sys.

Implementarea audio initiala expune analog Out 1-2 si In 1-2, stereo,
44.1/48 kHz, PCM16 sau PCM32 cu 24 biti valizi. Transportul este WaveRT
cu pozitie citita din hardware. Notificarile WaveRT prin evenimente nu sunt
expuse. Celelalte canale, MIDI, ADAT/S/PDIF si compatibilitatea ASIO completa
nu trebuie considerate validate sau disponibile doar fiindca apar in consola.
Limitare cunoscuta: sleep/resume inchide transportul vechi; dupa revenire,
aplicatia trebuie sa inchida si sa redeschida streamurile. Restaurarea automata
a streamurilor active la suspend/resume nu este implementata in aceasta versiune.

Consola originala Echo 8.6 este proprietatea furnizorului. Executabilul ei si
celelalte fisiere originale se obtin din installerul pe care il detii; nu fac
parte din distributia publica a acestui proiect. Codul nou ofera separat
interfata de compatibilitate folosita de lansatorul inclus in proiect.

Pachetul instalabil trebuie sa contina impreuna EchoLayla.inf, EchoLayla.sys
si un EchoLayla.cat nou, generat dupa ultima compilare. Nu reutiliza catalogul
semnat al driverului Echo 8.6: acesta nu poate autentifica fisierele noi.
Semnarea de test nu echivaleaza cu semnarea Microsoft pentru distributie.
Nu se instaleaza nimic automat si niciun script din acest pachet nu modifica
Secure Boot, Memory Integrity sau configuratia de securitate Windows.

Testarea se face dupa montarea placii si pregatirea unui sistem pentru
drivere de test. Pastreaza installerul original pentru revenire. Cu PC-ul
oprit, verifica montarea cardului si alimentarea Molex a adaptorului Delock.

Ordinea primei verificari pe hardware:
1. Verifica ID-ul hardware de mai sus si starea dispozitivului in Device
   Manager. Salveaza erorile exacte daca incarcarea esueaza.
2. Verifica aparitia celor doua endpointuri: Layla 3G Analog Out 1-2 si
   Layla 3G Analog In 1-2; verifica deschiderea consolei originale prin
   lansatorul de compatibilitate si citirea starii reale a cardului.
3. La volum mic si clock intern, testeaza un fisier WAV cunoscut la
   48 kHz/16 bit. Apoi 44.1 kHz/16 bit si 24 biti in container de 32.
   Foloseste aceeasi rata pentru redare si inregistrare simultana.
4. Verifica oprire/pornire redare, inchiderea aplicatiei, duplex si o
   inregistrare de loopback. Noteaza durata, bufferul, rata si eventualele
   distorsiuni. Nu echivala simpla aparitie a endpointurilor cu audio corect.
5. Testeaza separat disable/enable, restart, sleep/resume si schimbarea
   resurselor. Driver Verifier se foloseste doar pe sistemul de test, cu
   posibilitate de recuperare. Testarea ASIO necesita implementarea si
   verificarea explicita a contractului ASIO, separat de WaveRT.

La raportarea unui rezultat include build-ul Windows, modelul placii de
baza, slotul PCIe folosit, ID-ul adaptorului, rata, formatul, aplicatia si
daca distorsiunea apare la redare, captura sau ambele. Nu modifica mai multe
variabile simultan. Problema cu ASM1083 ramane o ipoteza de verificat.
