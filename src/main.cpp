
#include <Arduino.h>
#include <DHT.h>
#include <FastLED.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <string.h>

// =======================
// PINES
// =======================

#define NUM_LEDS 60
#define DATA_PIN 13
#define CLOCK_PIN 12
#define DHT_PIN 4
#define LDR_PIN 34

#define DHTTYPE DHT11

// =======================
// CONFIGURACIÓN
// =======================

constexpr float RESISTENCIA_SERIE_LDR = 10000.0;
constexpr int ADC_MAXIMO = 4095;

constexpr unsigned long INTERVALO_LECTURA = 2000;
constexpr unsigned long INTERVALO_TRANSICION = 10;
constexpr uint32_t DURACION_INCUBACION_MINUTOS = 5;
constexpr uint64_t DURACION_INCUBACION_MS =
  DURACION_INCUBACION_MINUTOS * 60ULL * 1000ULL;

// Temperatura
constexpr float TEMP_FRIA = 20.0;
constexpr float TEMP_CALIDA = 26.0;

// Humedad
constexpr float HUM_SECA = 40.0;
constexpr float HUM_HUMEDA = 65.0;

// Luminosidad (resistencia LDR)
constexpr float LDR_OSCURA = 100000.0;
constexpr float LDR_MEDIA = 10000.0;
constexpr float LDR_BRIGHT = 1000.0;

// Brillo
constexpr uint8_t BRILLO_MINIMO = 10;

// =======================
// OBJETOS
// =======================

CRGB leds[NUM_LEDS];

DHT dht(DHT_PIN, DHTTYPE);

constexpr char BLE_SERVICE_UUID[] = "6E400001-B5A3-F393-E0A9-E50E24DCCA9E";
constexpr char BLE_RX_UUID[] = "6E400002-B5A3-F393-E0A9-E50E24DCCA9E";
constexpr char BLE_TX_UUID[] = "6E400003-B5A3-F393-E0A9-E50E24DCCA9E";

BLECharacteristic *caracteristicaTX = nullptr;
volatile bool clienteBLEConectado = false;
volatile uint16_t clienteBLEConnId = UINT16_MAX;
volatile uint8_t comandoPendiente = 0;
String identidadClientePendiente;
String identidadClienteActual;
String identidadPropietaria;

enum class NivelAmbiental : uint8_t {
  Bajo,
  Medio,
  Alto
};

enum class EstadoIncubacion : uint8_t {
  Detenido,
  Activo,
  Eclosionado,
  Error
};

// =======================
// VARIABLES
// =======================

EstadoIncubacion estadoIncubacion = EstadoIncubacion::Detenido;

unsigned long ultimaLectura = 0;
unsigned long ultimaTransicion = 0;
uint64_t inicioIncubacionMs = 0;
uint32_t idIncubacion = 0;
uint32_t muestrasValidas = 0;
uint32_t secuenciaMuestra = 0;

uint32_t conteoTemperatura[3] = {};
uint32_t conteoHumedad[3] = {};
uint32_t conteoLuz[3] = {};
uint32_t ultimaVezTemperatura[3] = {};
uint32_t ultimaVezHumedad[3] = {};
uint32_t ultimaVezLuz[3] = {};

float sumaTemperatura = 0;
float sumaHumedad = 0;
float sumaResistenciaLDR = 0;
float ultimaTemperatura = 0;
float ultimaHumedad = 0;
float ultimaResistenciaLDR = 0;
int ultimaLecturaADC = 0;
bool hayLecturaValida = false;

uint8_t indiceCriaturaNacida = 0;
uint32_t idEclosion = 0;
NivelAmbiental temperaturaDominante = NivelAmbiental::Bajo;
NivelAmbiental humedadDominante = NivelAmbiental::Bajo;
NivelAmbiental luzDominante = NivelAmbiental::Bajo;
float temperaturaMediaEclosion = 0;
float humedadMediaEclosion = 0;
float resistenciaMediaEclosion = 0;

CRGB colorActual = CRGB::Black;
CRGB colorObjetivo = CRGB::Black;

uint8_t brilloActual = BRILLO_MINIMO;
uint8_t brilloObjetivo = BRILLO_MINIMO;

NivelAmbiental clasificarTemperatura(float temperatura) {
  if (temperatura < TEMP_FRIA)
    return NivelAmbiental::Bajo;
  if (temperatura < TEMP_CALIDA)
    return NivelAmbiental::Medio;
  return NivelAmbiental::Alto;
}

NivelAmbiental clasificarHumedad(float humedad) {
  if (humedad < HUM_SECA)
    return NivelAmbiental::Bajo;
  if (humedad < HUM_HUMEDA)
    return NivelAmbiental::Medio;
  return NivelAmbiental::Alto;
}

NivelAmbiental clasificarLuz(float resistencia) {
  if (resistencia >= LDR_OSCURA)
    return NivelAmbiental::Bajo;
  if (resistencia > LDR_MEDIA)
    return NivelAmbiental::Medio;
  return NivelAmbiental::Alto;
}

const char *nombreNivel(NivelAmbiental nivel, uint8_t sensor) {
  static const char *const nombresTemperatura[] = {
    "FRIO", "TEMPLADO", "CALIDO"
  };
  static const char *const nombresHumedad[] = {
    "SECO", "EQUILIBRADO", "HUMEDO"
  };
  static const char *const nombresLuz[] = {
    "OSCURIDAD", "NATURAL", "LUMINOSO"
  };

  uint8_t indice = static_cast<uint8_t>(nivel);
  if (sensor == 0)
    return nombresTemperatura[indice];
  if (sensor == 1)
    return nombresHumedad[indice];
  return nombresLuz[indice];
}

NivelAmbiental nivelDominante(
  const uint32_t conteo[3],
  const uint32_t ultimaVez[3]
) {
  uint8_t dominante = 0;

  for (uint8_t i = 1; i < 3; i++) {
    if (conteo[i] > conteo[dominante] ||
        (conteo[i] == conteo[dominante] &&
         ultimaVez[i] > ultimaVez[dominante])) {
      dominante = i;
    }
  }

  return static_cast<NivelAmbiental>(dominante);
}

void reiniciarDatosIncubacion() {
  memset(conteoTemperatura, 0, sizeof(conteoTemperatura));
  memset(conteoHumedad, 0, sizeof(conteoHumedad));
  memset(conteoLuz, 0, sizeof(conteoLuz));
  memset(ultimaVezTemperatura, 0, sizeof(ultimaVezTemperatura));
  memset(ultimaVezHumedad, 0, sizeof(ultimaVezHumedad));
  memset(ultimaVezLuz, 0, sizeof(ultimaVezLuz));

  muestrasValidas = 0;
  secuenciaMuestra = 0;
  sumaTemperatura = 0;
  sumaHumedad = 0;
  sumaResistenciaLDR = 0;
  hayLecturaValida = false;
  indiceCriaturaNacida = 0;
  idEclosion = 0;
}

class CallbacksServidorBLE : public BLEServerCallbacks {
  void onConnect(
    BLEServer *servidor,
    esp_ble_gatts_cb_param_t *param
  ) override {
    if (clienteBLEConectado) {
      servidor->disconnect(param->connect.conn_id);
      return;
    }

    clienteBLEConectado = true;
    clienteBLEConnId = param->connect.conn_id;
    identidadClienteActual = "";
  }

  void onDisconnect(
    BLEServer *servidor,
    esp_ble_gatts_cb_param_t *param
  ) override {
    if (param->disconnect.conn_id != clienteBLEConnId)
      return;

    clienteBLEConectado = false;
    clienteBLEConnId = UINT16_MAX;
    identidadClienteActual = "";
    BLEDevice::startAdvertising();
  }
};

bool identidadValida(const String &identidad) {
  if (identidad.length() != 32)
    return false;

  for (uint8_t i = 0; i < identidad.length(); i++) {
    char caracter = identidad[i];
    bool esHexadecimal =
      (caracter >= '0' && caracter <= '9') ||
      (caracter >= 'A' && caracter <= 'F');
    if (!esHexadecimal)
      return false;
  }

  return true;
}

class CallbacksComandoBLE : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *caracteristica) override {
    String comando = caracteristica->getValue();

    comando.trim();
    comando.toUpperCase();

    int separador = comando.indexOf(':');
    String accion = separador < 0
      ? comando
      : comando.substring(0, separador);
    String identidad = separador < 0
      ? ""
      : comando.substring(separador + 1);
    identidad.trim();

    if (accion == "INICIA") {
      if (identidadValida(identidad)) {
        identidadClientePendiente = identidad;
        comandoPendiente = 1;
      } else {
        comandoPendiente = 4;
      }
    } else if (accion == "STOP") {
      comandoPendiente = 2;
    } else if (accion == "ESTADO" || accion == "GET") {
      if (identidad.length() == 0 || identidadValida(identidad)) {
        identidadClientePendiente = identidad;
        comandoPendiente = 3;
      } else {
        comandoPendiente = 4;
      }
    }
  }
};

// =======================
// INTERPOLACIÓN
// =======================

float interpolar(float valor, float minimo, float maximo) {

  return constrain(
    (valor - minimo) / (maximo - minimo),
    0.0,
    1.0
  );
}

// =======================
// NIVELES DE TEMPERATURA
// =======================

String nivelTemperatura(float t) {

  if (t < TEMP_FRIA) return "BAJO - FRIO";

  if (t < TEMP_CALIDA) return "MEDIO - TEMPLADO";

  return "ALTO - CALIDO";
}

// =======================
// NIVELES DE HUMEDAD
// =======================

String nivelHumedad(float h) {

  if (h < HUM_SECA) return "BAJO - SECO";

  if (h < HUM_HUMEDA) return "MEDIO - EQUILIBRADO";

  return "ALTO - HUMEDO";
}

// =======================
// NIVELES DE LUMINOSIDAD
// =======================

String nivelLuz(float resistencia) {

  if (resistencia >= LDR_OSCURA)
    return "BAJO - OSCURIDAD";

  if (resistencia > LDR_MEDIA)
    return "MEDIO - NATURAL";

  return "ALTO - LUMINOSO";
}

// =======================
// COLOR SEGÚN TEMPERATURA
// =======================

CRGB obtenerColorTemperatura(float t) {

  if (t <= TEMP_FRIA)
    return CRGB::Blue;

  if (t >= TEMP_CALIDA)
    return CRGB::Red;

  float proporcion = interpolar(
    t, TEMP_FRIA, TEMP_CALIDA
  );

  // Azul -> Violeta -> Rojo

  if (proporcion < 0.5) {

    return blend(
      CRGB::Blue,
      CRGB::Purple,
      proporcion * 2 * 255
    );

  } else {

    return blend(
      CRGB::Purple,
      CRGB::Red,
      (proporcion - 0.5) * 2 * 255
    );
  }
}

// =======================
// SATURACIÓN SEGÚN HUMEDAD
// =======================

CRGB aplicarHumedad(CRGB color, float h) {

  uint8_t saturacion;

  if (h <= HUM_SECA) {

    saturacion = 40;

  } else if (h >= HUM_HUMEDA) {

    saturacion = 255;

  } else {

    saturacion = 40 + interpolar(
      h, HUM_SECA, HUM_HUMEDA
    ) * 215;
  }

  CHSV hsv = rgb2hsv_approximate(color);

  hsv.s = saturacion;

  return CRGB(hsv);
}

// =======================
// BRILLO SEGÚN LUMINOSIDAD
// =======================

uint8_t obtenerBrillo(float resistencia) {

  resistencia = constrain(
    resistencia,
    LDR_BRIGHT,
    LDR_OSCURA
  );

  float proporcion = interpolar(
    LDR_OSCURA - resistencia,
    0,
    LDR_OSCURA - LDR_BRIGHT
  );

  return BRILLO_MINIMO +
    proporcion * (255 - BRILLO_MINIMO);
}

// =======================
// ACTUALIZAR OBJETIVOS LED
// =======================

void actualizarObjetivos(
  float temperatura,
  float humedad,
  float resistenciaLDR
) {

  CRGB colorTemperatura =
    obtenerColorTemperatura(temperatura);

  colorObjetivo =
    aplicarHumedad(colorTemperatura, humedad);

  brilloObjetivo =
    obtenerBrillo(resistenciaLDR);
}

// =======================
// TRANSICIÓN GRADUAL LED
// =======================

void actualizarTransicion() {

  unsigned long ahora = millis();

  if (ahora - ultimaTransicion < INTERVALO_TRANSICION)
    return;

  ultimaTransicion = ahora;

  // Transición de color

  colorActual = blend(
    colorActual,
    colorObjetivo,
    12
  );

  // Transición de brillo

  if (brilloActual < brilloObjetivo)
    brilloActual++;

  else if (brilloActual > brilloObjetivo)
    brilloActual--;

  FastLED.setBrightness(brilloActual);

  fill_solid(
    leds,
    NUM_LEDS,
    colorActual
  );

  FastLED.show();
}

// =======================
// ENVIAR INFORMACIÓN
// =======================

void enviarMensaje(String mensaje) {

  Serial.println(mensaje);

  if (clienteBLEConectado && caracteristicaTX != nullptr) {
    String mensajeBLE = mensaje;

    mensajeBLE.replace("T_NIVEL:BAJO - FRIO", "T_NIVEL:FRIO");
    mensajeBLE.replace("T_NIVEL:MEDIO - TEMPLADO", "T_NIVEL:TEMPLADO");
    mensajeBLE.replace("T_NIVEL:ALTO - CALIDO", "T_NIVEL:CALIDO");
    mensajeBLE.replace("H_NIVEL:BAJO - SECO", "H_NIVEL:SECO");
    mensajeBLE.replace("H_NIVEL:MEDIO - EQUILIBRADO", "H_NIVEL:EQUILIBRADO");
    mensajeBLE.replace("H_NIVEL:ALTO - HUMEDO", "H_NIVEL:HUMEDO");
    mensajeBLE.replace("L_NIVEL:BAJO - OSCURIDAD", "L_NIVEL:OSCURIDAD");
    mensajeBLE.replace("L_NIVEL:MEDIO - NATURAL", "L_NIVEL:NATURAL");
    mensajeBLE.replace("L_NIVEL:ALTO - LUMINOSO", "L_NIVEL:LUMINOSO");

    caracteristicaTX->setValue(mensajeBLE.c_str());
    caracteristicaTX->notify();
  }
}

uint32_t segundosRestantes() {
  uint64_t ahoraMs = static_cast<uint64_t>(esp_timer_get_time()) / 1000ULL;
  uint64_t transcurrido = ahoraMs - inicioIncubacionMs;
  if (transcurrido >= DURACION_INCUBACION_MS)
    return 0;

  uint64_t restante = DURACION_INCUBACION_MS - transcurrido;
  return static_cast<uint32_t>((restante + 999) / 1000ULL);
}

uint32_t duracionIncubacionSegundos() {
  return static_cast<uint32_t>(DURACION_INCUBACION_MS / 1000ULL);
}

void enviarConteos(const char *prefijo, const uint32_t conteo[3]) {
  for (uint8_t i = 0; i < 3; i++) {
    enviarMensaje(String(prefijo) + String(i) + ":" + String(conteo[i]));
  }
}

void enviarLecturaActual() {
  if (!hayLecturaValida)
    return;

  enviarMensaje("T:" + String(ultimaTemperatura, 1));
  enviarMensaje("T_NIVEL:" + nivelTemperatura(ultimaTemperatura));
  enviarMensaje("H:" + String(ultimaHumedad, 1));
  enviarMensaje("H_NIVEL:" + nivelHumedad(ultimaHumedad));
  enviarMensaje("L_ADC:" + String(ultimaLecturaADC));
  enviarMensaje("L_RES:" + String(ultimaResistenciaLDR, 0));
  enviarMensaje("L_NIVEL:" + nivelLuz(ultimaResistenciaLDR));

  if (muestrasValidas > 0) {
    enviarMensaje(
      "DOM_T:" + String(nombreNivel(
        nivelDominante(conteoTemperatura, ultimaVezTemperatura), 0
      ))
    );
    enviarMensaje(
      "DOM_H:" + String(nombreNivel(
        nivelDominante(conteoHumedad, ultimaVezHumedad), 1
      ))
    );
    enviarMensaje(
      "DOM_L:" + String(nombreNivel(
        nivelDominante(conteoLuz, ultimaVezLuz), 2
      ))
    );
    enviarMensaje("MUESTRAS:" + String(muestrasValidas));
  }
}

void enviarResultadoEclosion() {
  enviarMensaje("ESTADO:ECLOSIONADO");
  enviarMensaje(
    "DURATION:" + String(duracionIncubacionSegundos())
  );
  enviarMensaje("REMAIN:0");

  String id = String(idEclosion, HEX);
  id.toUpperCase();
  while (id.length() < 8)
    id = "0" + id;

  enviarMensaje("ID:" + id);
  enviarMensaje("DOM_T:" + String(nombreNivel(temperaturaDominante, 0)));
  enviarMensaje("DOM_H:" + String(nombreNivel(humedadDominante, 1)));
  enviarMensaje("DOM_L:" + String(nombreNivel(luzDominante, 2)));
  enviarMensaje("MEDIA_T:" + String(temperaturaMediaEclosion, 1));
  enviarMensaje("MEDIA_H:" + String(humedadMediaEclosion, 1));
  enviarMensaje("MEDIA_L:" + String(resistenciaMediaEclosion, 0));
  enviarMensaje("MUESTRAS:" + String(muestrasValidas));
  enviarConteos("TC", conteoTemperatura);
  enviarConteos("HC", conteoHumedad);
  enviarConteos("LC", conteoLuz);

  // La combinación se envía al final para que el cliente tenga antes sus datos.
  enviarMensaje("ECLOSION:" + String(indiceCriaturaNacida));
}

void enviarEstadoActual(const String &identidadCliente) {
  if (estadoIncubacion == EstadoIncubacion::Activo) {
    enviarMensaje("ESTADO:ACTIVO");
    enviarMensaje(
      "DURATION:" + String(duracionIncubacionSegundos())
    );
    enviarMensaje("REMAIN:" + String(segundosRestantes()));
    enviarLecturaActual();
    return;
  }

  if (estadoIncubacion == EstadoIncubacion::Eclosionado) {
    if (identidadCliente == identidadPropietaria) {
      enviarResultadoEclosion();
    } else {
      enviarMensaje("ESTADO:RECLAMADO");
    }
    return;
  }

  if (estadoIncubacion == EstadoIncubacion::Error) {
    enviarMensaje("ESTADO:ERROR");
    enviarMensaje("ERROR:SIN_MUESTRAS");
    return;
  }

  enviarMensaje("ESTADO:DETENIDO");
}

void apagarLeds() {
  colorActual = CRGB::Black;
  colorObjetivo = CRGB::Black;
  brilloActual = BRILLO_MINIMO;
  brilloObjetivo = BRILLO_MINIMO;

  FastLED.setBrightness(BRILLO_MINIMO);
  FastLED.clear();
  FastLED.show();
}

// =======================
// APAGAR SISTEMA
// =======================

void apagarSistema() {
  estadoIncubacion = EstadoIncubacion::Detenido;
  reiniciarDatosIncubacion();
  identidadClienteActual = "";
  identidadPropietaria = "";
  apagarLeds();

  enviarMensaje("ESTADO:DETENIDO");
}

void iniciarIncubacion(const String &identidadCliente) {
  if (!identidadValida(identidadCliente)) {
    enviarMensaje("ERROR:IDENTIDAD_REQUERIDA");
    return;
  }

  if (estadoIncubacion == EstadoIncubacion::Activo) {
    enviarEstadoActual(identidadCliente);
    return;
  }

  if (estadoIncubacion == EstadoIncubacion::Eclosionado &&
      identidadCliente != identidadPropietaria) {
    enviarMensaje("ESTADO:RECLAMADO");
    return;
  }

  reiniciarDatosIncubacion();
  estadoIncubacion = EstadoIncubacion::Activo;
  identidadClienteActual = identidadCliente;
  identidadPropietaria = identidadCliente;
  inicioIncubacionMs =
    static_cast<uint64_t>(esp_timer_get_time()) / 1000ULL;
  idIncubacion = esp_random();
  ultimaLectura = millis() - INTERVALO_LECTURA;

  enviarMensaje("ESTADO:ACTIVO");
  enviarMensaje(
    "DURATION:" + String(duracionIncubacionSegundos())
  );
  enviarMensaje("REMAIN:" + String(segundosRestantes()));
}

void completarIncubacion() {
  if (muestrasValidas == 0) {
    estadoIncubacion = EstadoIncubacion::Error;
    apagarLeds();
    enviarMensaje("ERROR:SIN_MUESTRAS");
    enviarMensaje("ESTADO:ERROR");
    return;
  }

  temperaturaDominante =
    nivelDominante(conteoTemperatura, ultimaVezTemperatura);
  humedadDominante =
    nivelDominante(conteoHumedad, ultimaVezHumedad);
  luzDominante = nivelDominante(conteoLuz, ultimaVezLuz);

  indiceCriaturaNacida =
    static_cast<uint8_t>(temperaturaDominante) * 9 +
    static_cast<uint8_t>(humedadDominante) * 3 +
    static_cast<uint8_t>(luzDominante) + 1;
  idEclosion = idIncubacion;
  temperaturaMediaEclosion = sumaTemperatura / muestrasValidas;
  humedadMediaEclosion = sumaHumedad / muestrasValidas;
  resistenciaMediaEclosion = sumaResistenciaLDR / muestrasValidas;

  estadoIncubacion = EstadoIncubacion::Eclosionado;
  apagarLeds();
  if (clienteBLEConectado &&
      identidadClienteActual == identidadPropietaria) {
    enviarResultadoEclosion();
  } else {
    enviarMensaje("ESTADO:ECLOSIONADO");
  }
}

// =======================
// BLUETOOTH
// =======================

void revisarBluetooth() {

  uint8_t comando = comandoPendiente;
  comandoPendiente = 0;
  String identidadCliente = identidadClientePendiente;
  identidadClientePendiente = "";

  if (comando == 1) {
    iniciarIncubacion(identidadCliente);
  } else if (comando == 2) {
    apagarSistema();
  } else if (comando == 3) {
    identidadClienteActual = identidadCliente;
    enviarEstadoActual(identidadCliente);
  } else if (comando == 4) {
    enviarMensaje("ERROR:IDENTIDAD_REQUERIDA");
  }
}

// =======================
// LEER SENSORES
// =======================

void leerSensores() {

  float temperatura = dht.readTemperature();
  float humedad = dht.readHumidity();

  int lecturaADC = constrain(
    analogRead(LDR_PIN),
    1,
    ADC_MAXIMO - 1
  );

  float resistenciaLDR =
    RESISTENCIA_SERIE_LDR *
    (ADC_MAXIMO - lecturaADC) /
    lecturaADC;

  // Comprobar DHT11

  if (isnan(temperatura) || isnan(humedad)) {

    enviarMensaje("ERROR:DHT11");

    return;
  }

  ultimaTemperatura = temperatura;
  ultimaHumedad = humedad;
  ultimaResistenciaLDR = resistenciaLDR;
  ultimaLecturaADC = lecturaADC;
  hayLecturaValida = true;

  NivelAmbiental nivelT = clasificarTemperatura(temperatura);
  NivelAmbiental nivelH = clasificarHumedad(humedad);
  NivelAmbiental nivelL = clasificarLuz(resistenciaLDR);

  secuenciaMuestra++;
  muestrasValidas++;
  conteoTemperatura[static_cast<uint8_t>(nivelT)]++;
  conteoHumedad[static_cast<uint8_t>(nivelH)]++;
  conteoLuz[static_cast<uint8_t>(nivelL)]++;
  ultimaVezTemperatura[static_cast<uint8_t>(nivelT)] = secuenciaMuestra;
  ultimaVezHumedad[static_cast<uint8_t>(nivelH)] = secuenciaMuestra;
  ultimaVezLuz[static_cast<uint8_t>(nivelL)] = secuenciaMuestra;
  sumaTemperatura += temperatura;
  sumaHumedad += humedad;
  sumaResistenciaLDR += resistenciaLDR;

  // Actualizar LED

  actualizarObjetivos(
    temperatura,
    humedad,
    resistenciaLDR
  );

  // Mostrar temperatura

  enviarMensaje(
    "T:" + String(temperatura, 1)
  );

  enviarMensaje(
    "T_NIVEL:" + nivelTemperatura(temperatura)
  );

  // Mostrar humedad

  enviarMensaje(
    "H:" + String(humedad, 1)
  );

  enviarMensaje(
    "H_NIVEL:" + nivelHumedad(humedad)
  );

  // Mostrar luminosidad

  enviarMensaje(
    "L_ADC:" + String(lecturaADC)
  );

  enviarMensaje(
    "L_RES:" + String(resistenciaLDR, 0)
  );

  enviarMensaje(
    "L_NIVEL:" + nivelLuz(resistenciaLDR)
  );

  enviarMensaje(
    "DOM_T:" + String(nombreNivel(
      nivelDominante(conteoTemperatura, ultimaVezTemperatura), 0
    ))
  );
  enviarMensaje(
    "DOM_H:" + String(nombreNivel(
      nivelDominante(conteoHumedad, ultimaVezHumedad), 1
    ))
  );
  enviarMensaje(
    "DOM_L:" + String(nombreNivel(
      nivelDominante(conteoLuz, ultimaVezLuz), 2
    ))
  );
  enviarMensaje("MUESTRAS:" + String(muestrasValidas));
  enviarMensaje("REMAIN:" + String(segundosRestantes()));

  enviarMensaje("--------------------");
}

// =======================
// SETUP
// =======================

void setup() {

  Serial.begin(115200);

  BLEDevice::init("Huevo_ESP32");
  BLEDevice::setMTU(185);

  BLEServer *servidorBLE = BLEDevice::createServer();
  servidorBLE->setCallbacks(new CallbacksServidorBLE());

  BLEService *servicioBLE =
    servidorBLE->createService(BLE_SERVICE_UUID);

  caracteristicaTX = servicioBLE->createCharacteristic(
    BLE_TX_UUID,
    BLECharacteristic::PROPERTY_READ |
      BLECharacteristic::PROPERTY_NOTIFY
  );
  caracteristicaTX->addDescriptor(new BLE2902());

  BLECharacteristic *caracteristicaRX =
    servicioBLE->createCharacteristic(
      BLE_RX_UUID,
      BLECharacteristic::PROPERTY_WRITE |
        BLECharacteristic::PROPERTY_WRITE_NR
    );
  caracteristicaRX->setCallbacks(new CallbacksComandoBLE());

  servicioBLE->start();
  BLEAdvertising *anunciosBLE = BLEDevice::getAdvertising();
  anunciosBLE->addServiceUUID(BLE_SERVICE_UUID);
  anunciosBLE->setScanResponse(true);
  BLEDevice::startAdvertising();

  dht.begin();

  analogReadResolution(12);

  FastLED.addLeds<APA102, DATA_PIN, CLOCK_PIN, BGR>(
    leds,
    NUM_LEDS
  );

  FastLED.setBrightness(BRILLO_MINIMO);

  FastLED.clear();
  FastLED.show();

  Serial.println("HUEVO AMBIENTAL INICIADO");
  Serial.println("BLE: Huevo_ESP32");
  Serial.println("Servicio BLE listo");
  Serial.println("Esperando comando INICIA...");
}

// =======================
// LOOP
// =======================

void loop() {

  revisarBluetooth();

  if (estadoIncubacion != EstadoIncubacion::Activo)
    return;

  uint32_t ahora = millis();

  // Lectura de sensores cada 2 segundos

  if (ahora - ultimaLectura >= INTERVALO_LECTURA) {

    ultimaLectura = ahora;

    leerSensores();
  }

  if (estadoIncubacion == EstadoIncubacion::Activo &&
      static_cast<uint64_t>(esp_timer_get_time()) / 1000ULL -
        inicioIncubacionMs >= DURACION_INCUBACION_MS) {
    completarIncubacion();
  }

  // Transición continua de los LED

  if (estadoIncubacion == EstadoIncubacion::Activo)
    actualizarTransicion();
}
