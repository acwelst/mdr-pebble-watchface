// MacroData Refinement phone side.
//
// Reads the location name and temperature from the Pebble app's weather
// plugin (the user's first weather location, which follows the phone)
// and forwards them to the watch. No weather API key or internet access
// needed; the Pebble app already fetches this.

var latest = null;

function sendLatest() {
  if (!latest) {
    return;
  }
  Pebble.sendAppMessage(latest,
    function(e) { console.log('Location/weather sent'); },
    function(e) { console.log('Location/weather send failed'); }
  );
}

function toCelsius(reading) {
  if (reading.unit === '°F') {
    return (reading.value - 32) * 5 / 9;
  }
  return reading.value;
}

function subscribeToWeather() {
  Pebble.subscribeToSource({
    category: 'weather',
    item: 'location',
    properties: ['name', 'temperature'],
    onData: function(update) {
      var here = update.instances && update.instances[0];
      if (!here || !here.properties) {
        return;
      }
      var message = {};
      var name = here.properties.name;
      if (name && name.longText && name.longText.text) {
        message.LOCATION = name.longText.text;
      } else if (name && name.shortText && name.shortText.text) {
        message.LOCATION = name.shortText.text;
      }
      var temperature = here.properties.temperature;
      if (temperature && temperature.numericValue) {
        message.TEMPERATURE = Math.round(toCelsius(temperature.numericValue));
      }
      if (Object.keys(message).length > 0) {
        latest = message;
        sendLatest();
      }
    },
    onError: function(err) {
      console.log('Weather unavailable: ' + err.code + ' ' + err.message);
    }
  });
}

Pebble.addEventListener('ready', function(e) {
  subscribeToWeather();
});

Pebble.addEventListener('appmessage', function(e) {
  if (e.payload && e.payload.REQUEST_WEATHER) {
    sendLatest();
  }
});
