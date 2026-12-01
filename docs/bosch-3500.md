# Bosch Compress 3500 LWM / Rego 1000 v3.6 / Waveshare

Denna separata konfiguration bygger på användarens befintliga ESPHome-konfiguration och originalprojektets Rego 1000-drivrutin. Originalfilerna finns kvar oförändrade.

## Installationsförberedelser i ESPHome

1. Säkerhetskopiera befintlig bergvarmepump.yaml lokalt. Kopiera innehållet från [bosch-3500.example.yaml](../bosch-3500.example.yaml) till den befintliga enhetens YAML (behåll filnamnet och enhetsnamnet).
2. Lägg posterna från [secrets.bosch.example.yaml](../secrets.bosch.example.yaml) i den lokala secrets.yaml och ersätt platshållarna. Återanvänd befintlig API-nyckel om enheten redan är integrerad. Publicera aldrig nycklar eller lösenord.
3. För en testbranch ändras packages.ref till aktuell branch; efter merge används main.
4. Kör ESPHome Validate och därefter kompilering separat från värmepumpen. OTA använder API-nyckeln och kräver ESPHome 2026.9.0 eller nyare. Vid äldre firmware: följ ESPHomes migrationsguide eller programmera separat via USB.
5. Kontrollera Ethernet och Home Assistant på arbetsbänken. Låt behörig värmepumpstekniker utföra och verifiera eventuell intern anslutning, isolation och terminering.

## Filstruktur

| Paket | Innehåll |
| --- | --- |
| waveshare.yaml | ESP32-S3, Ethernet, CAN och logger |
| variables-v3.6.0.yaml | 1793 substitutionsdefinitioner inklusive CAN-suffix |
| temperatures.yaml | 8 temperaturer |
| heating.yaml | 3 bör-, start- och stoppvärden |
| additional-heat.yaml | 4 diagnostiska värden för eltillskott |
| statistics.yaml | 2 drifttidsräknare för eltillskott |
| operating-status.yaml | 7 binära statusar |

17 numeriska sensorer och 7 binära sensorer har samma namn och konfiguration som tidigare. Samtliga refererade substitutionsvariabler finns i v3.6-listan. Drifttidsräknarnas skalning är bevarad men måste verifieras mot pumpen. Enhetsnamnet är oförändrat. Inga styrande number/switch/climate-entiteter ingår. Sensorerna gör aktiva läsförfrågningar; detta är inte ett rent passivt CAN-läge. Konfigurationen ändrar inte pumpens inställningar.

## Teststatus och vidare arbete

Den modulära strukturen och referenserna har kontrollerats statiskt; full ESPHome-kompilering och praktisk verifiering återstår. Kontrollera att mätvärden motsvarar pumpens display och att äldre entitets-ID:n återanvänds innan gamla sensorer tas bort. Externa givare är fortfarande ett separat framtida projekt. Använd inte originalets skrivbara konfigurationspaket utan en separat säkerhets- och kompatibilitetsgranskning. För reproducerbara versioner kan ref senare låsas till en verifierad commit.

## Utökad övervakning (skrivskyddad)

| Paket | Innehåll |
| --- | --- |
| hysteresis.yaml | Min/max/aktuell diff, tidsfaktor |
| heating-curve.yaml | Lokala kurvoffset Y1–Y11, ändpunkter, DUT och beräknat värde |
| hot-water.yaml | Start/stopp och beräknat börvärde (skalning behöver verifieras) |
| diagnostics.yaml | Råa alarm- och statusvärden, kommunikationsräknare |
| compressor-statistics.yaml | Råa gångtids- och starträknare för värme och varmvatten |
| calculated-sensors.yaml | GT8−GT9 och GT10−GT11; ingen ny CAN-trafik |
| energy.yaml | Frivilligt experiment med tre energiräknare samt tillskottssignal; inte aktiverat som standard |

Värmekurvans Y-värden är lokala justeringar enligt originalprojektet, inte hela kurvans absoluta temperaturer. Y12 finns i variabellistan men originalets kurvpaket använder Y1–Y11. Ingen gissad tolkning av Y12. Råa räknare saknar enhet och state_class tills de verifierats. Vissa energifunktioner kan saknas på v3.6. Uteblivet svar är inte noll. Tillskottets faktiska kW kan inte antas från signalen eller maxeffekten. Temperaturdifferenser använder senast mottagna värden, ingen separat färskhetskontroll. Inga styrande entiteter, skrivkommandon eller rumsgivaremulering ingår. Aktiva läsförfrågningar förekommer. Testa firmware separat och verifiera kommunikation och värden efter teknikerinstallation.
