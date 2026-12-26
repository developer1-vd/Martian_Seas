#include "i18n.hpp"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string_view>
#include <unordered_map>

#include "accounts.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#endif

int gLang = LANG_EN;

namespace {

const char* const kNames[LANG_COUNT] = {"English", "Español", "Français", "Deutsch", "Português", "Русский"};
const char* const kCodes[LANG_COUNT] = {"en", "es", "fr", "de", "pt", "ru"};

// English, Spanish, French, German, Portuguese (Brazil), Russian.
// Proper names (guns, vehicles, places, planets, teams) are left as they are.
using Row = const char* [LANG_COUNT];
const Row kTable[] = {
    // --- menus
    {"a shooter on the red planet", "un shooter en el planeta rojo", "un jeu de tir sur la planète rouge", "ein Shooter auf dem roten Planeten",
     "um jogo de tiro no planeta vermelho", "шутер на красной планете"},
    {"Up/Down or mouse to choose    Enter select    Esc back", "Arriba/Abajo o ratón para elegir    Enter elegir    Esc volver",
     "Haut/Bas ou souris pour choisir    Entrée valider    Échap retour", "Hoch/Runter oder Maus zum Wählen    Enter auswählen    Esc zurück",
     "Cima/Baixo ou mouse para escolher    Enter selecionar    Esc voltar", "Вверх/Вниз или мышь — выбор    Enter — выбрать    Esc — назад"},
    {"Type, then Enter    Esc cancel", "Escribe y pulsa Enter    Esc cancelar", "Tapez, puis Entrée    Échap annuler",
     "Eingeben, dann Enter    Esc abbrechen", "Digite e tecle Enter    Esc cancelar", "Введите и нажмите Enter    Esc — отмена"},
    {"Press any key", "Pulsa cualquier tecla", "Appuyez sur une touche", "Beliebige Taste drücken", "Pressione qualquer tecla",
     "Нажмите любую клавишу"},
    {"Back", "Volver", "Retour", "Zurück", "Voltar", "Назад"},
    {"Language", "Idioma", "Langue", "Sprache", "Idioma", "Язык"},

    // --- start screen
    {"BATTLE THE BOTS", "COMBATE CONTRA BOTS", "AFFRONTEZ LES BOTS", "GEGEN BOTS KÄMPFEN", "LUTE CONTRA BOTS", "БОЙ С БОТАМИ"},
    {"Free For All", "Todos contra todos", "Chacun pour soi", "Jeder gegen jeden", "Todos contra todos", "Каждый за себя"},
    {"first to 15 kills", "gana quien llegue a 15 bajas", "le premier à 15 éliminations", "wer zuerst 15 Abschüsse hat", "o primeiro a 15 abates",
     "до 15 убийств"},
    {"Team Deathmatch", "Duelo por equipos", "Match à mort par équipe", "Team-Deathmatch", "Mata-mata em equipe", "Командный бой"},
    {"Ares vs. Olympus, first to 30", "Ares contra Olympus, a 30", "Ares contre Olympus, en 30", "Ares gegen Olympus, bis 30",
     "Ares x Olympus, até 30", "Ares против Olympus, до 30"},
    {"Last Man Standing", "Último en pie", "Dernier survivant", "Last Man Standing", "Último sobrevivente", "Последний выживший"},
    {"3 lives, last one wins", "3 vidas, gana el último", "3 vies, le dernier gagne", "3 Leben, der Letzte gewinnt", "3 vidas, o último vence",
     "3 жизни, побеждает последний"},
    {"MULTIPLAYER", "MULTIJUGADOR", "MULTIJOUEUR", "MEHRSPIELER", "MULTIJOGADOR", "СЕТЕВАЯ ИГРА"},
    {"Host a game", "Crear partida", "Héberger une partie", "Spiel hosten", "Hospedar partida", "Создать игру"},
    {"friends join, bots fill the rest", "se unen amigos, bots el resto", "vos amis viennent, des bots complètent",
     "Freunde kommen, Bots füllen auf", "amigos entram, bots completam", "друзья заходят, остальные — боты"},
    {"Join a game", "Unirse a una partida", "Rejoindre une partie", "Spiel beitreten", "Entrar em partida", "Присоединиться"},
    {"connect to a host", "conectar con un anfitrión", "se connecter à un hôte", "mit einem Host verbinden", "conectar a um host",
     "подключиться к хосту"},
    {"EXPLORE", "EXPLORAR", "EXPLORER", "ERKUNDEN", "EXPLORAR", "ИССЛЕДОВАНИЕ"},
    {"Explore Mars", "Explorar Marte", "Explorer Mars", "Mars erkunden", "Explorar Marte", "Исследовать Марс"},
    {"landmarks, day and night", "lugares, día y noche", "sites, jour et nuit", "Orte, Tag und Nacht", "marcos, dia e noite", "места, день и ночь"},
    {"Explore Space", "Explorar el espacio", "Explorer l'espace", "Weltall erkunden", "Explorar o espaço", "Исследовать космос"},
    {"planets, moons, a black hole", "planetas, lunas, un agujero negro", "planètes, lunes, un trou noir", "Planeten, Monde, ein Schwarzes Loch",
     "planetas, luas, um buraco negro", "планеты, луны, чёрная дыра"},
    {"Log in", "Iniciar sesión", "Se connecter", "Anmelden", "Entrar", "Войти"},
    {"Account", "Cuenta", "Compte", "Konto", "Conta", "Аккаунт"},
    {"guest now: log in to save stats", "invitado: inicia sesión para guardar", "invité : connectez-vous pour garder vos stats",
     "Gast: anmelden, um zu speichern", "convidado: entre para salvar", "гость: войдите, чтобы сохранять"},
    {"signed in as {0}", "sesión de {0}", "connecté : {0}", "angemeldet als {0}", "conectado como {0}", "вы вошли как {0}"},
    {"Settings", "Ajustes", "Paramètres", "Einstellungen", "Configurações", "Настройки"},
    {"graphics, cameras, mouse", "gráficos, cámaras, ratón", "graphismes, caméras, souris", "Grafik, Kameras, Maus", "gráficos, câmeras, mouse",
     "графика, камеры, мышь"},
    {"Quit", "Salir", "Quitter", "Beenden", "Sair", "Выход"},
    {"back to Earth", "de vuelta a la Tierra", "retour sur Terre", "zurück zur Erde", "de volta à Terra", "назад на Землю"},
    {"Playing as a guest", "Jugando como invitado", "Partie en invité", "Du spielst als Gast", "Jogando como convidado", "Игра гостем"},
    {"Signed in as {0}", "Sesión iniciada: {0}", "Connecté : {0}", "Angemeldet als {0}", "Conectado como {0}", "Вы вошли как {0}"},
    {"Arrows or mouse to choose    Enter to start", "Flechas o ratón para elegir    Enter para empezar",
     "Flèches ou souris pour choisir    Entrée pour lancer", "Pfeiltasten oder Maus zum Wählen    Enter zum Starten",
     "Setas ou mouse para escolher    Enter para começar", "Стрелки или мышь — выбор    Enter — старт"},

    // --- settings and pause
    {"Resume", "Continuar", "Reprendre", "Weiter", "Continuar", "Продолжить"},
    {"Camera", "Cámara", "Caméra", "Kamera", "Câmera", "Камера"},
    {"Graphics", "Gráficos", "Graphismes", "Grafik", "Gráficos", "Графика"},
    {"Ultra (4K supersampled)", "Ultra (supermuestreo 4K)", "Ultra (suréchantillonnage 4K)", "Ultra (4K-Supersampling)", "Ultra (supersampling 4K)",
     "Ультра (суперсэмплинг 4K)"},
    {"High", "Alta", "Élevée", "Hoch", "Alta", "Высокая"},
    {"Standard", "Estándar", "Standard", "Standard", "Padrão", "Стандарт"},
    {"Auto quality", "Calidad automática", "Qualité auto", "Automatische Qualität", "Qualidade automática", "Автокачество"},
    {"Camera on foot", "Cámara a pie", "Caméra à pied", "Kamera zu Fuß", "Câmera a pé", "Камера пешком"},
    {"Camera in space", "Cámara en el espacio", "Caméra dans l'espace", "Kamera im All", "Câmera no espaço", "Камера в космосе"},
    {"Mouse speed", "Velocidad del ratón", "Vitesse de la souris", "Mausgeschwindigkeit", "Velocidade do mouse", "Скорость мыши"},
    {"Invert mouse", "Invertir ratón", "Inverser la souris", "Maus invertieren", "Inverter mouse", "Инверсия мыши"},
    {"Fullscreen", "Pantalla completa", "Plein écran", "Vollbild", "Tela cheia", "Полный экран"},
    {"Show FPS", "Mostrar FPS", "Afficher les FPS", "FPS anzeigen", "Mostrar FPS", "Показывать FPS"},
    {"on", "sí", "oui", "an", "sim", "вкл"},
    {"off", "no", "non", "aus", "não", "выкл"},
    {"Leave", "Abandonar partida", "Quitter la partie", "Spiel verlassen", "Sair da partida", "Покинуть игру"},
    {"Paused", "En pausa", "Pause", "Pausiert", "Pausado", "Пауза"},
    {"(V to change)", "(V para cambiar)", "(V pour changer)", "(V zum Wechseln)", "(V para trocar)", "(V — сменить)"},
    {"First person", "Primera persona", "Première personne", "Ego-Perspektive", "Primeira pessoa", "От первого лица"},
    {"Over the shoulder", "Sobre el hombro", "Par-dessus l'épaule", "Über die Schulter", "Sobre o ombro", "Из-за плеча"},
    {"Chase", "Persecución", "Poursuite", "Verfolger", "Perseguição", "Сзади"},
    {"Orbit", "Órbita", "Orbite", "Orbit", "Órbita", "Орбита"},
    {"Top down", "Cenital", "Vue de dessus", "Von oben", "Visão de cima", "Сверху"},
    {"Cockpit", "Cabina", "Cockpit", "Cockpit", "Cabine", "Кабина"},

    // --- accounts
    {"Log in to keep your stats", "Inicia sesión para guardar tus estadísticas", "Connectez-vous pour garder vos stats",
     "Melde dich an, um deine Statistik zu speichern", "Entre para salvar suas estatísticas", "Войдите, чтобы сохранять статистику"},
    {"Create account", "Crear cuenta", "Créer un compte", "Konto erstellen", "Criar conta", "Создать аккаунт"},
    {"Play as guest", "Jugar como invitado", "Jouer en invité", "Als Gast spielen", "Jogar como convidado", "Играть как гость"},
    {"Account name", "Nombre de la cuenta", "Nom du compte", "Kontoname", "Nome da conta", "Имя аккаунта"},
    {"Pick an account name (3-12 letters, numbers, _ -)", "Elige un nombre de cuenta (3-12 letras, números, _ -)",
     "Choisissez un nom de compte (3-12 lettres, chiffres, _ -)", "Wähle einen Kontonamen (3-12 Buchstaben, Ziffern, _ -)",
     "Escolha um nome de conta (3-12 letras, números, _ -)", "Придумайте имя (3-12 латинских букв, цифр, _ -)"},
    {"Password", "Contraseña", "Mot de passe", "Passwort", "Senha", "Пароль"},
    {"Type the password again", "Escribe la contraseña otra vez", "Retapez le mot de passe", "Passwort wiederholen", "Digite a senha novamente",
     "Введите пароль ещё раз"},
    {"The passwords did not match.", "Las contraseñas no coinciden.", "Les mots de passe ne correspondent pas.",
     "Die Passwörter stimmen nicht überein.", "As senhas não coincidem.", "Пароли не совпадают."},
    {"Account created. Welcome, {0}!", "Cuenta creada. ¡Te damos la bienvenida, {0}!", "Compte créé. Bienvenue, {0} !",
     "Konto erstellt. Willkommen, {0}!", "Conta criada. Boas-vindas, {0}!", "Аккаунт создан. Добро пожаловать, {0}!"},
    {"Playing as a guest - nothing is saved", "Jugando como invitado: no se guarda nada", "Partie en invité : rien n'est enregistré",
     "Du spielst als Gast - nichts wird gespeichert", "Jogando como convidado: nada é salvo", "Игра гостем — ничего не сохраняется"},
    {"Log in or create an account", "Inicia sesión o crea una cuenta", "Se connecter ou créer un compte", "Anmelden oder Konto erstellen",
     "Entrar ou criar uma conta", "Войти или создать аккаунт"},
    {"Account: {0}", "Cuenta: {0}", "Compte : {0}", "Konto: {0}", "Conta: {0}", "Аккаунт: {0}"},
    {"My stats", "Mis estadísticas", "Mes stats", "Meine Statistik", "Minhas estatísticas", "Моя статистика"},
    {"Change password", "Cambiar contraseña", "Changer le mot de passe", "Passwort ändern", "Alterar senha", "Сменить пароль"},
    {"Log out", "Cerrar sesión", "Se déconnecter", "Abmelden", "Sair da conta", "Выйти из аккаунта"},
    {"Delete account", "Eliminar cuenta", "Supprimer le compte", "Konto löschen", "Excluir conta", "Удалить аккаунт"},
    {"Could not read your account.", "No se pudo leer tu cuenta.", "Impossible de lire votre compte.", "Dein Konto konnte nicht gelesen werden.",
     "Não foi possível ler sua conta.", "Не удалось прочитать аккаунт."},
    {"Stats for {0}", "Estadísticas de {0}", "Stats de {0}", "Statistik von {0}", "Estatísticas de {0}", "Статистика: {0}"},
    {"Matches played", "Partidas jugadas", "Parties jouées", "Gespielte Matches", "Partidas jogadas", "Сыграно матчей"},
    {"Matches won", "Partidas ganadas", "Parties gagnées", "Gewonnene Matches", "Partidas vencidas", "Выиграно матчей"},
    {"Kills", "Bajas", "Éliminations", "Abschüsse", "Abates", "Убийства"},
    {"Deaths", "Muertes", "Morts", "Tode", "Mortes", "Смерти"},
    {"Kill/death ratio", "Relación bajas/muertes", "Ratio éliminations/morts", "K/D-Verhältnis", "Proporção abates/mortes",
     "Соотношение убийств и смертей"},
    {"Landmarks found", "Lugares descubiertos", "Sites découverts", "Entdeckte Orte", "Marcos encontrados", "Найдено мест"},
    {"Worlds visited", "Mundos visitados", "Mondes visités", "Besuchte Welten", "Mundos visitados", "Посещено миров"},
    {"Time played", "Tiempo jugado", "Temps de jeu", "Spielzeit", "Tempo jogado", "Время в игре"},
    {"Current password", "Contraseña actual", "Mot de passe actuel", "Aktuelles Passwort", "Senha atual", "Текущий пароль"},
    {"New password", "Nueva contraseña", "Nouveau mot de passe", "Neues Passwort", "Nova senha", "Новый пароль"},
    {"New password again", "Repite la nueva contraseña", "Retapez le nouveau mot de passe", "Neues Passwort wiederholen", "Repita a nova senha",
     "Повторите новый пароль"},
    {"The new passwords did not match.", "Las contraseñas nuevas no coinciden.", "Les nouveaux mots de passe ne correspondent pas.",
     "Die neuen Passwörter stimmen nicht überein.", "As novas senhas não coincidem.", "Новые пароли не совпадают."},
    {"Password changed.", "Contraseña cambiada.", "Mot de passe changé.", "Passwort geändert.", "Senha alterada.", "Пароль изменён."},
    {"Type your password to delete {0} for good", "Escribe tu contraseña para borrar {0} para siempre",
     "Tapez votre mot de passe pour supprimer {0} définitivement", "Passwort eingeben, um {0} endgültig zu löschen",
     "Digite sua senha para excluir {0} de vez", "Введите пароль, чтобы навсегда удалить {0}"},
    {"Account deleted.", "Cuenta eliminada.", "Compte supprimé.", "Konto gelöscht.", "Conta excluída.", "Аккаунт удалён."},
    {"Name must be 3 to 12 characters.", "El nombre debe tener de 3 a 12 caracteres.", "Le nom doit faire 3 à 12 caractères.",
     "Der Name muss 3 bis 12 Zeichen lang sein.", "O nome deve ter de 3 a 12 caracteres.", "Имя должно быть от 3 до 12 символов."},
    {"Use only letters, numbers, _ and -.", "Usa solo letras, números, _ y -.", "Uniquement des lettres, chiffres, _ et -.",
     "Nur Buchstaben, Ziffern, _ und -.", "Use apenas letras, números, _ e -.", "Только латинские буквы, цифры, _ и -."},
    {"That name is reserved.", "Ese nombre está reservado.", "Ce nom est réservé.", "Dieser Name ist reserviert.", "Esse nome é reservado.",
     "Это имя зарезервировано."},
    {"Password must be at least 4 characters.", "La contraseña debe tener al menos 4 caracteres.", "Le mot de passe doit faire au moins 4 caractères.",
     "Das Passwort muss mindestens 4 Zeichen lang sein.", "A senha deve ter pelo menos 4 caracteres.", "Пароль должен быть не короче 4 символов."},
    {"That name is taken.", "Ese nombre ya está en uso.", "Ce nom est déjà pris.", "Dieser Name ist vergeben.", "Esse nome já está em uso.",
     "Это имя занято."},
    {"Wrong name or password.", "Nombre o contraseña incorrectos.", "Nom ou mot de passe incorrect.", "Falscher Name oder falsches Passwort.",
     "Nome ou senha incorretos.", "Неверное имя или пароль."},
    {"Account not found.", "Cuenta no encontrada.", "Compte introuvable.", "Konto nicht gefunden.", "Conta não encontrada.", "Аккаунт не найден."},
    {"Current password is wrong.", "La contraseña actual es incorrecta.", "Le mot de passe actuel est incorrect.", "Das aktuelle Passwort ist falsch.",
     "A senha atual está incorreta.", "Текущий пароль неверен."},
    {"New password must be at least 4 characters.", "La nueva contraseña debe tener al menos 4 caracteres.",
     "Le nouveau mot de passe doit faire au moins 4 caractères.", "Das neue Passwort muss mindestens 4 Zeichen lang sein.",
     "A nova senha deve ter pelo menos 4 caracteres.", "Новый пароль должен быть не короче 4 символов."},
    {"Wrong password.", "Contraseña incorrecta.", "Mot de passe incorrect.", "Falsches Passwort.", "Senha incorreta.", "Неверный пароль."},
    {"could not read {0}", "no se pudo leer {0}", "impossible de lire {0}", "{0} konnte nicht gelesen werden", "não foi possível ler {0}",
     "не удалось прочитать {0}"},
    {"could not write {0}", "no se pudo escribir {0}", "impossible d'écrire {0}", "{0} konnte nicht geschrieben werden", "não foi possível gravar {0}",
     "не удалось записать {0}"},
    {"could not save {0}", "no se pudo guardar {0}", "impossible d'enregistrer {0}", "{0} konnte nicht gespeichert werden",
     "não foi possível salvar {0}", "не удалось сохранить {0}"},

    // --- starting a game
    {"Anywhere - a random spot", "Cualquier sitio: un punto al azar", "N'importe où : un lieu au hasard", "Irgendwo - ein zufälliger Ort",
     "Qualquer lugar: um ponto aleatório", "Где угодно — случайная точка"},
    {"any latitude and longitude on the planet", "cualquier latitud y longitud del planeta", "n'importe quelle latitude et longitude",
     "beliebige Breite und Länge auf dem Planeten", "qualquer latitude e longitude do planeta", "любая широта и долгота планеты"},
    {"Where on Mars?", "¿Dónde en Marte?", "Où sur Mars ?", "Wo auf dem Mars?", "Onde em Marte?", "Где на Марсе?"},
    {"Landing on Mars...", "Aterrizando en Marte...", "Atterrissage sur Mars...", "Landung auf dem Mars...", "Pousando em Marte...",
     "Посадка на Марс..."},
    {"Building the arena...", "Construyendo la arena...", "Construction de l'arène...", "Die Arena wird gebaut...", "Construindo a arena...",
     "Строим арену..."},
    {"Landed at {0} - {1}", "Aterrizaje en {0}: {1}", "Atterrissage : {0} - {1}", "Gelandet: {0} - {1}", "Pouso em {0}: {1}", "Посадка: {0} — {1}"},
    {"Battle at {0} - {1}", "Batalla en {0}: {1}", "Bataille : {0} - {1}", "Schlacht: {0} - {1}", "Batalha em {0}: {1}", "Битва: {0} — {1}"},
    {"Touchdown on Mars!", "¡Aterrizaje en Marte!", "Atterrissage sur Mars !", "Aufgesetzt auf dem Mars!", "Pouso em Marte!", "Посадка на Марс!"},
    {"Your name in this game", "Tu nombre en esta partida", "Votre nom dans cette partie", "Dein Name in diesem Spiel", "Seu nome nesta partida",
     "Ваше имя в этой игре"},
    {"Host - pick a mode", "Crear partida: elige un modo", "Héberger : choisissez un mode", "Hosten - Modus wählen", "Hospedar: escolha um modo",
     "Создать игру — выберите режим"},
    {"Port", "Puerto", "Port", "Port", "Porta", "Порт"},
    {"Host address", "Dirección del anfitrión", "Adresse de l'hôte", "Host-Adresse", "Endereço do host", "Адрес хоста"},
    {"Generating the solar system...", "Generando el sistema solar...", "Génération du système solaire...", "Das Sonnensystem entsteht...",
     "Gerando o sistema solar...", "Создаём солнечную систему..."},

    // --- multiplayer
    {"Could not host on port {0}: {1}", "No se pudo abrir la partida en el puerto {0}: {1}", "Impossible d'héberger sur le port {0} : {1}",
     "Hosten auf Port {0} fehlgeschlagen: {1}", "Não foi possível hospedar na porta {0}: {1}", "Не удалось открыть игру на порту {0}: {1}"},
    {"Server up - friends can join now", "Servidor listo: tus amigos ya pueden unirse", "Serveur prêt : vos amis peuvent rejoindre",
     "Server läuft - Freunde können jetzt beitreten", "Servidor no ar: amigos já podem entrar", "Сервер запущен — друзья могут подключаться"},
    {"Hosting on port {0}", "Partida en el puerto {0}", "Hébergé sur le port {0}", "Host auf Port {0}", "Hospedando na porta {0}", "Игра на порту {0}"},
    {"(others join at {0})", "(los demás se unen en {0})", "(les autres rejoignent sur {0})", "(andere verbinden sich mit {0})", "(outros entram em {0})",
     "(адрес для подключения: {0})"},
    {"people {0}   bots {1}", "personas {0}   bots {1}", "joueurs {0}   bots {1}", "Menschen {0}   Bots {1}", "pessoas {0}   bots {1}",
     "людей {0}   ботов {1}"},
    {"Connecting to {0} ...", "Conectando con {0} ...", "Connexion à {0} ...", "Verbinde mit {0} ...", "Conectando a {0} ...", "Подключение к {0} ..."},
    {"Could not connect: {0}", "No se pudo conectar: {0}", "Connexion impossible : {0}", "Verbindung fehlgeschlagen: {0}",
     "Não foi possível conectar: {0}", "Не удалось подключиться: {0}"},
    {"That game is full.", "Esa partida está llena.", "Cette partie est pleine.", "Das Spiel ist voll.", "Essa partida está cheia.",
     "Эта игра заполнена."},
    {"No answer from the host.", "El anfitrión no responde.", "L'hôte ne répond pas.", "Keine Antwort vom Host.", "O host não respondeu.",
     "Хост не отвечает."},
    {"Lost connection to the host.", "Se perdió la conexión con el anfitrión.", "Connexion à l'hôte perdue.", "Verbindung zum Host verloren.",
     "Conexão com o host perdida.", "Связь с хостом потеряна."},
    {"Connected to {0}", "Conectado a {0}", "Connecté à {0}", "Verbunden mit {0}", "Conectado a {0}", "Подключено к {0}"},
    {"Waiting for the host...", "Esperando al anfitrión...", "En attente de l'hôte...", "Warte auf den Host...", "Aguardando o host...",
     "Ожидание хоста..."},

    // --- HUD
    {"WINGSUIT", "TRAJE ALADO", "WINGSUIT", "WINGSUIT", "WINGSUIT", "ВИНГСЬЮТ"},
    {"JETPACK", "JETPACK", "JETPACK", "JETPACK", "JETPACK", "ДЖЕТПАК"},
    {"alt {0} m", "alt. {0} m", "alt. {0} m", "Höhe {0} m", "alt. {0} m", "выс. {0} м"},
    {"Lives", "Vidas", "Vies", "Leben", "Vidas", "Жизни"},
    {"Leader {0}  {1}/{2}", "Líder {0}  {1}/{2}", "En tête : {0}  {1}/{2}", "Führung: {0}  {1}/{2}", "Líder {0}  {1}/{2}", "Лидер {0}  {1}/{2}"},
    {"Ares {0} - {1} Olympus   (to {2}, you are {3})", "Ares {0} - {1} Olympus   (a {2}, tu equipo: {3})",
     "Ares {0} - {1} Olympus   (en {2}, votre équipe : {3})", "Ares {0} - {1} Olympus   (bis {2}, dein Team: {3})",
     "Ares {0} - {1} Olympus   (até {2}, sua equipe: {3})", "Ares {0} - {1} Olympus   (до {2}, ваша команда: {3})"},
    {"Standing {0}", "En pie: {0}", "Encore debout : {0}", "Noch dabei: {0}", "De pé: {0}", "В строю: {0}"},
    {"W/S throttle  A/D turn  Space up  Ctrl down  F get out", "W/S acelerar  A/D girar  Espacio subir  Ctrl bajar  F salir",
     "W/S gaz  A/D tourner  Espace monter  Ctrl descendre  F sortir", "W/S Schub  A/D drehen  Leertaste hoch  Strg runter  F aussteigen",
     "W/S acelerar  A/D virar  Espaço subir  Ctrl descer  F sair", "W/S тяга  A/D поворот  Пробел вверх  Ctrl вниз  F выйти"},
    {"W/S drive  A/D steer  Ctrl handbrake  F get out", "W/S conducir  A/D girar  Ctrl freno de mano  F salir",
     "W/S rouler  A/D diriger  Ctrl frein à main  F sortir", "W/S fahren  A/D lenken  Strg Handbremse  F aussteigen",
     "W/S dirigir  A/D virar  Ctrl freio de mão  F sair", "W/S ехать  A/D руль  Ctrl ручник  F выйти"},
    {"Riding along - shoot away!  F get out", "De pasajero: ¡a disparar!  F salir", "Passager : tirez à volonté !  F sortir",
     "Mitfahrer - Feuer frei!  F aussteigen", "De carona: pode atirar!  F sair", "Вы пассажир — стреляйте!  F выйти"},
    {"F  drive the {0}", "F  conducir: {0}", "F  conduire : {0}", "F  {0} fahren", "F  dirigir: {0}", "F  сесть за руль: {0}"},
    {"F  ride in the {0}", "F  subir: {0}", "F  monter : {0}", "F  in {0} mitfahren", "F  entrar: {0}", "F  сесть в {0}"},
    {"G  open the wingsuit", "G  abrir el traje alado", "G  ouvrir la wingsuit", "G  Wingsuit öffnen", "G  abrir o wingsuit", "G  раскрыть вингсьют"},
    {"Look down: dive for speed   Look up: climb   Turn to steer   Space: rocket boost   G: close",
     "Mira abajo: picado   Mira arriba: subir   Gira para dirigir   Espacio: impulso   G: cerrar",
     "Regard en bas : piqué   Regard en haut : montée   Tournez pour diriger   Espace : boost   G : fermer",
     "Nach unten: Sturzflug   Nach oben: steigen   Drehen zum Lenken   Leertaste: Raketenschub   G: schließen",
     "Olhe para baixo: mergulho   Olhe para cima: subida   Vire para guiar   Espaço: impulso   G: fechar",
     "Взгляд вниз: пике   Вверх: набор высоты   Поворот: руление   Пробел: ускорение   G: сложить"},
    {"U  launch the lander into space!", "U  ¡lanza el módulo al espacio!", "U  lancez l'atterrisseur dans l'espace !", "U  Lander ins All starten!",
     "U  lance o módulo ao espaço!", "U  запустить модуль в космос!"},
    {"ELIMINATED - spectating", "ELIMINADO: de espectador", "ÉLIMINÉ : spectateur", "AUSGESCHIEDEN - Zuschauer", "ELIMINADO: assistindo",
     "ВЫБЫЛИ — наблюдение"},
    {"You were taken out by {0}", "Te eliminó {0}", "Éliminé par {0}", "Erwischt von {0}", "Você foi abatido por {0}", "Вас сразил {0}"},
    {"You died", "Has muerto", "Vous êtes mort", "Du bist gestorben", "Você morreu", "Вы погибли"},
    {"Back in {0}", "Vuelves en {0}", "Retour dans {0}", "Zurück in {0}", "Volta em {0}", "Возрождение через {0}"},
    {"Next match in {0}", "Siguiente partida en {0}", "Prochaine partie dans {0}", "Nächstes Match in {0}", "Próxima partida em {0}",
     "Следующий матч через {0}"},
    {"NAME", "NOMBRE", "NOM", "NAME", "NOME", "ИМЯ"},
    {"TEAM", "EQUIPO", "ÉQUIPE", "TEAM", "EQUIPE", "КОМАНДА"},
    {"LIVES", "VIDAS", "VIES", "LEBEN", "VIDAS", "ЖИЗНИ"},
    {"(bot)", "(bot)", "(bot)", "(Bot)", "(bot)", "(бот)"},
    {"Discovered {0}/{1}", "Descubierto {0}/{1}", "Découvert {0}/{1}", "Entdeckt {0}/{1}", "Descoberto {0}/{1}", "Найдено {0}/{1}"},
    {"Sol {0}", "Sol {0}", "Sol {0}", "Sol {0}", "Sol {0}", "Сол {0}"},
    {"Signal  {0} m", "Señal  {0} m", "Signal  {0} m", "Signal  {0} m", "Sinal  {0} m", "Сигнал  {0} м"},
    {"Everything on this map found!", "¡Has encontrado todo en este mapa!", "Tout a été trouvé sur cette carte !", "Alles auf dieser Karte gefunden!",
     "Tudo neste mapa foi encontrado!", "На этой карте найдено всё!"},
    {"WASD move  Mouse look  Space jump/jetpack  G wingsuit  F vehicles  V camera  Esc menu",
     "WASD mover  Ratón mirar  Espacio saltar/jetpack  G traje alado  F vehículos  V cámara  Esc menú",
     "WASD bouger  Souris regarder  Espace sauter/jetpack  G wingsuit  F véhicules  V caméra  Échap menu",
     "WASD bewegen  Maus umsehen  Leertaste springen/Jetpack  G Wingsuit  F Fahrzeuge  V Kamera  Esc Menü",
     "WASD mover  Mouse olhar  Espaço pular/jetpack  G wingsuit  F veículos  V câmera  Esc menu",
     "WASD ходьба  Мышь обзор  Пробел прыжок/ранец  G вингсьют  F транспорт  V камера  Esc меню"},
    {"WASD move  Mouse aim  Click fire  Space jump/jetpack  G wingsuit  F vehicles  1-9/wheel guns  V camera  Tab scores  Esc menu",
     "WASD mover  Ratón apuntar  Clic disparar  Espacio saltar/jetpack  G traje alado  F vehículos  1-9/rueda armas  V cámara  Tab puntos  Esc menú",
     "WASD bouger  Souris viser  Clic tirer  Espace sauter/jetpack  G wingsuit  F véhicules  1-9/molette armes  V caméra  Tab scores  Échap menu",
     "WASD bewegen  Maus zielen  Klick feuern  Leertaste springen/Jetpack  G Wingsuit  F Fahrzeuge  1-9/Mausrad Waffen  V Kamera  Tab Punkte  Esc Menü",
     "WASD mover  Mouse mirar  Clique atirar  Espaço pular/jetpack  G wingsuit  F veículos  1-9/roda armas  V câmera  Tab placar  Esc menu",
     "WASD ходьба  Мышь прицел  Клик огонь  Пробел прыжок/ранец  G вингсьют  F транспорт  1-9/колесо оружие  V камера  Tab счёт  Esc меню"},
    {"Speed {0}", "Velocidad {0}", "Vitesse {0}", "Tempo {0}", "Velocidade {0}", "Скорость {0}"},
    {"Nearest {0}", "Más cercano: {0}", "Plus proche : {0}", "Nächstes: {0}", "Mais próximo: {0}", "Ближайшее: {0}"},
    {"Mouse steer  W/S thrust  Shift boost  A/D turn  Space brake  Alt drift  V camera  Esc menu    Fly into Mars to land",
     "Ratón dirigir  W/S empuje  Shift turbo  A/D girar  Espacio frenar  Alt derrapar  V cámara  Esc menú    Vuela hacia Marte para aterrizar",
     "Souris diriger  W/S poussée  Maj boost  A/D tourner  Espace freiner  Alt dérive  V caméra  Échap menu    Foncez sur Mars pour atterrir",
     "Maus steuern  W/S Schub  Umschalt Boost  A/D drehen  Leertaste bremsen  Alt driften  V Kamera  Esc Menü    Zum Landen auf den Mars zufliegen",
     "Mouse guiar  W/S empuxo  Shift turbo  A/D virar  Espaço frear  Alt derivar  V câmera  Esc menu    Voe até Marte para pousar",
     "Мышь руль  W/S тяга  Shift ускорение  A/D поворот  Пробел тормоз  Alt дрейф  V камера  Esc меню    Летите к Марсу для посадки"},

    // --- game modes and places
    {"Uncharted ground", "Terreno inexplorado", "Terre inconnue", "Unerforschtes Gelände", "Terreno inexplorado", "Неизведанная земля"},
    {"frozen polar ground", "suelo polar helado", "sol polaire gelé", "gefrorener Polarboden", "solo polar congelado", "мёрзлая полярная земля"},
    {"somewhere nobody has walked before", "un lugar que nadie ha pisado", "un lieu où personne n'a jamais marché", "wo noch niemand gegangen ist",
     "um lugar que ninguém pisou", "место, где ещё никто не ходил"},
    {"an old lake bed ringed by crater walls", "un antiguo lecho de lago rodeado de paredes de cráter", "un ancien lit de lac cerclé de parois de cratère",
     "ein altes Seebett, umringt von Kraterwänden", "um antigo leito de lago cercado por paredes de cratera", "древнее дно озера в кольце стен кратера"},
    {"Mount Sharp rises in layered terraces", "el monte Sharp se alza en terrazas", "le mont Sharp s'élève en terrasses", "Mount Sharp ragt in Terrassen auf",
     "o monte Sharp ergue-se em terraços", "гора Шарп поднимается террасами"},
    {"a canyon deeper than any on Earth", "un cañón más profundo que cualquiera de la Tierra", "un canyon plus profond que tous ceux de la Terre",
     "ein Canyon, tiefer als jeder auf der Erde", "um cânion mais fundo que qualquer um da Terra", "каньон глубже любого на Земле"},
    {"lava slopes of the biggest volcano known", "laderas de lava del mayor volcán conocido", "les pentes de lave du plus grand volcan connu",
     "Lavahänge des größten bekannten Vulkans", "encostas de lava do maior vulcão conhecido", "лавовые склоны крупнейшего известного вулкана"},
    {"a vast low basin of drifting dunes", "una vasta cuenca de dunas errantes", "un vaste bassin de dunes mouvantes", "ein weites Becken voller Wanderdünen",
     "uma vasta bacia de dunas errantes", "огромная низина с кочующими дюнами"},
    {"flat plains peppered with craters", "llanuras salpicadas de cráteres", "des plaines criblées de cratères", "flache Ebenen voller Krater",
     "planícies salpicadas de crateras", "равнины, усеянные кратерами"},
    {"a maze of collapsed valleys", "un laberinto de valles hundidos", "un labyrinthe de vallées effondrées", "ein Labyrinth eingestürzter Täler",
     "um labirinto de vales desabados", "лабиринт обрушившихся долин"},
    {"layered ice and frozen dust", "hielo en capas y polvo helado", "glace en couches et poussière gelée", "geschichtetes Eis und gefrorener Staub",
     "gelo em camadas e poeira congelada", "слоистый лёд и мёрзлая пыль"},

    // --- match feed
    {"{0} vaporized {1}", "{0} vaporizó a {1}", "{0} a vaporisé {1}", "{0} hat {1} verdampft", "{0} vaporizou {1}", "{0} испарил {1}"},
    {"{0} zapped {1}", "{0} electrocutó a {1}", "{0} a foudroyé {1}", "{0} hat {1} gegrillt", "{0} eletrocutou {1}", "{0} прошил {1}"},
    {"{0} blasted {1}", "{0} reventó a {1}", "{0} a explosé {1}", "{0} hat {1} weggepustet", "{0} detonou {1}", "{0} взорвал {1}"},
    {"{0} dusted {1}", "{0} hizo polvo a {1}", "{0} a réduit {1} en poussière", "{0} hat {1} zu Staub gemacht", "{0} transformou {1} em pó",
     "{0} стёр в пыль {1}"},
    {"{0} fried {1}", "{0} frió a {1}", "{0} a frit {1}", "{0} hat {1} gebraten", "{0} fritou {1}", "{0} зажарил {1}"},
    {"{0} melted {1}", "{0} derritió a {1}", "{0} a fait fondre {1}", "{0} hat {1} geschmolzen", "{0} derreteu {1}", "{0} расплавил {1}"},
    {"{0} ran over {1}", "{0} atropelló a {1}", "{0} a écrasé {1}", "{0} hat {1} überfahren", "{0} atropelou {1}", "{0} переехал {1}"},
    {"{0} is out!", "¡{0} queda fuera!", "{0} est éliminé !", "{0} ist raus!", "{0} está fora!", "{0} выбывает!"},
    {"{0} wins with {1} kills!", "¡{0} gana con {1} bajas!", "{0} gagne avec {1} éliminations !", "{0} gewinnt mit {1} Abschüssen!",
     "{0} vence com {1} abates!", "{0} побеждает, убийств: {1}!"},
    {"It's a draw!", "¡Empate!", "Égalité !", "Unentschieden!", "Empate!", "Ничья!"},
    {"Team {0} wins!", "¡Gana el equipo {0}!", "L'équipe {0} gagne !", "Team {0} gewinnt!", "A equipe {0} vence!", "Команда {0} побеждает!"},
    {"{0} is the last one standing!", "¡{0} es el último en pie!", "{0} est le dernier survivant !", "{0} ist als Letzter übrig!",
     "{0} é o último sobrevivente!", "{0} — последний выживший!"},
    {"Time! {0} wins.", "¡Tiempo! Gana {0}.", "Temps écoulé ! {0} gagne.", "Zeit! {0} gewinnt.", "Tempo! {0} vence.", "Время! Побеждает {0}."},
    {"{0} picked up the {1}", "{0} cogió: {1}", "{0} a ramassé : {1}", "{0} hat {1} aufgehoben", "{0} pegou: {1}", "{0} подобрал {1}"},
    {"Discovered: {0}", "Descubierto: {0}", "Découvert : {0}", "Entdeckt: {0}", "Descoberto: {0}", "Найдено: {0}"},
    {"{0} joined", "{0} se ha unido", "{0} a rejoint la partie", "{0} ist beigetreten", "{0} entrou", "{0} подключился"},
    {"{0} left", "{0} se ha ido", "{0} est parti", "{0} hat das Spiel verlassen", "{0} saiu", "{0} вышел"},
    {"{0} flew into a wall", "{0} se estrelló contra un muro", "{0} s'est écrasé contre un mur", "{0} ist gegen eine Wand geflogen",
     "{0} voou contra uma parede", "{0} влетел в стену"},
    {"{0} hit the ground too hard", "{0} se dio un golpe demasiado fuerte contra el suelo", "{0} a heurté le sol trop fort",
     "{0} ist zu hart aufgeschlagen", "{0} bateu no chão com força demais", "{0} слишком жёстко приземлился"},
    {"{0} is driving the {1}", "{0} conduce: {1}", "{0} conduit : {1}", "{0} fährt {1}", "{0} está dirigindo: {1}", "{0} за рулём: {1}"},
    {"{0} hopped in the {1}", "{0} se subió: {1}", "{0} est monté : {1}", "{0} ist in {1} eingestiegen", "{0} entrou: {1}", "{0} сел в {1}"},
    {"{0} wrecked a {1}", "{0} destrozó: {1}", "{0} a détruit : {1}", "{0} hat {1} zerstört", "{0} destruiu: {1}", "{0} разбил {1}"},

    // --- rover bots
    {"B  deploy a rover bot", "B  desplegar un robot rover", "B  déployer un robot rover", "B  Rover-Bot aussetzen", "B  lançar um robô rover",
     "B  выпустить робота-ровера"},
    {"Rover bot in {0} s", "Robot rover en {0} s", "Robot rover dans {0} s", "Rover-Bot in {0} s", "Robô rover em {0} s", "Робот-ровер через {0} с"},
    {"Rover bots {0}/{1}", "Robots rover {0}/{1}", "Robots rover {0}/{1}", "Rover-Bots {0}/{1}", "Robôs rover {0}/{1}", "Роботы-роверы {0}/{1}"},
    {"{0} deployed a rover bot", "{0} desplegó un robot rover", "{0} a déployé un robot rover", "{0} hat einen Rover-Bot ausgesetzt",
     "{0} lançou um robô rover", "{0} выпустил робота-ровера"},
    {"{0}'s rover bot got {1}", "El robot rover de {0} eliminó a {1}", "Le robot rover de {0} a eu {1}", "Der Rover-Bot von {0} hat {1} erwischt",
     "O robô rover de {0} abateu {1}", "Робот-ровер игрока {0} уничтожил {1}"},
    {"{0}'s rover bot was destroyed", "El robot rover de {0} fue destruido", "Le robot rover de {0} a été détruit", "Der Rover-Bot von {0} wurde zerstört",
     "O robô rover de {0} foi destruído", "Робот-ровер игрока {0} уничтожен"},

    // --- space
    {"Hard landing on Mars!", "¡Aterrizaje forzoso en Marte!", "Atterrissage brutal sur Mars !", "Harte Landung auf dem Mars!",
     "Pouso forçado em Marte!", "Жёсткая посадка на Марс!"},
    {"Touchdown on Mars.", "Aterrizaje en Marte.", "Atterrissage sur Mars.", "Aufgesetzt auf dem Mars.", "Pouso em Marte.", "Посадка на Марс."},
    {"Too hot! Shields pushed you back.", "¡Demasiado calor! Los escudos te han repelido.", "Trop chaud ! Les boucliers vous ont repoussé.",
     "Zu heiß! Die Schilde haben dich zurückgestoßen.", "Quente demais! Os escudos te empurraram.", "Слишком жарко! Щиты отбросили вас."},
    {"Spaghettified! The ship rebuilt you near Mars.", "¡Espaguetizado! La nave te reconstruyó cerca de Marte.",
     "Spaghettifié ! Le vaisseau vous a reconstruit près de Mars.", "Spaghettifiziert! Das Schiff hat dich beim Mars neu zusammengesetzt.",
     "Espaguetificado! A nave te reconstruiu perto de Marte.", "Спагеттификация! Корабль восстановил вас у Марса."},
    {"Bonk! You bumped into {0}.", "¡Bonk! Chocaste con {0}.", "Bonk ! Vous avez percuté {0}.", "Bonk! Du bist gegen {0} gestoßen.",
     "Bonk! Você bateu em {0}.", "Бум! Вы врезались в {0}."},
    // Online accounts
    {"Online passwords must be at least 8 characters.", "Las contraseñas en línea deben tener al menos 8 caracteres.", "Les mots de passe en ligne doivent faire au moins 8 caractères.", "Online-Passwörter müssen mindestens 8 Zeichen lang sein.", "Senhas online devem ter pelo menos 8 caracteres.", "Онлайн-пароль должен быть не короче 8 символов."},
    {"That port number is not right.", "Ese número de puerto no es válido.", "Ce numéro de port n'est pas valide.", "Diese Portnummer stimmt nicht.", "Esse número de porta não é válido.", "Неверный номер порта."},
    {"That server address is not right.", "Esa dirección de servidor no es válida.", "Cette adresse de serveur n'est pas valide.", "Diese Serveradresse stimmt nicht.", "Esse endereço de servidor não é válido.", "Неверный адрес сервера."},
    {"A server outside your home network needs https:// (see the server's README).", "Un servidor fuera de tu red doméstica necesita https:// (mira el README del servidor).", "Un serveur hors de votre réseau local doit utiliser https:// (voir le README du serveur).", "Ein Server außerhalb deines Heimnetzes braucht https:// (siehe README des Servers).", "Um servidor fora da sua rede local precisa de https:// (veja o README do servidor).", "Серверу вне домашней сети нужен https:// (см. README сервера)."},
    {"{0} answered, but it does not look like a Martian Seas server.", "{0} respondió, pero no parece un servidor de Martian Seas.", "{0} a répondu, mais ce n'est pas un serveur Martian Seas.", "{0} hat geantwortet, ist aber kein Martian-Seas-Server.", "{0} respondeu, mas não parece um servidor do Martian Seas.", "{0} ответил, но это не сервер Martian Seas."},
    {"Use it anyway", "Usarlo de todos modos", "L'utiliser quand même", "Trotzdem verwenden", "Usar mesmo assim", "Всё равно использовать"},
    {"for a server that is not running yet", "para un servidor que aún no está en marcha", "pour un serveur pas encore démarré", "für einen Server, der noch nicht läuft", "para um servidor que ainda não está rodando", "для сервера, который ещё не запущен"},
    {"Could not reach the online server {0}: {1}", "No se pudo conectar con el servidor en línea {0}: {1}", "Impossible de joindre le serveur en ligne {0} : {1}", "Der Online-Server {0} ist nicht erreichbar: {1}", "Não foi possível conectar ao servidor online {0}: {1}", "Не удалось связаться с онлайн-сервером {0}: {1}"},
    {"The online server said: {0}", "El servidor en línea dijo: {0}", "Le serveur en ligne a répondu : {0}", "Der Online-Server meldet: {0}", "O servidor online disse: {0}", "Ответ онлайн-сервера: {0}"},
    {"Your online session has ended. Log in again.", "Tu sesión en línea ha terminado. Vuelve a iniciar sesión.", "Votre session en ligne est terminée. Reconnectez-vous.", "Deine Online-Sitzung ist abgelaufen. Melde dich erneut an.", "Sua sessão online terminou. Entre novamente.", "Онлайн-сессия закончилась. Войдите снова."},
    {"The online server was too busy to save your stats.", "El servidor en línea estaba demasiado ocupado para guardar tus estadísticas.", "Le serveur en ligne était trop occupé pour enregistrer vos statistiques.", "Der Online-Server war zu beschäftigt, um deine Statistiken zu speichern.", "O servidor online estava ocupado demais para salvar suas estatísticas.", "Онлайн-сервер был слишком занят, чтобы сохранить статистику."},
    {"The server key is wrong: check Settings -> Online server.", "La clave del servidor es incorrecta: revisa Ajustes -> Servidor en línea.", "La clé du serveur est incorrecte : vérifiez Paramètres -> Serveur en ligne.", "Der Serverschlüssel ist falsch: prüfe Einstellungen -> Online-Server.", "A chave do servidor está errada: verifique Configurações -> Servidor online.", "Неверный ключ сервера: проверьте Настройки -> Онлайн-сервер."},
    {"Name of the account on this computer", "Nombre de la cuenta en este ordenador", "Nom du compte sur cet ordinateur", "Name des Kontos auf diesem Computer", "Nome da conta neste computador", "Имя аккаунта на этом компьютере"},
    {"There is no account with that name on this computer.", "No hay ninguna cuenta con ese nombre en este ordenador.", "Aucun compte de ce nom sur cet ordinateur.", "Auf diesem Computer gibt es kein Konto mit diesem Namen.", "Não há conta com esse nome neste computador.", "На этом компьютере нет аккаунта с таким именем."},
    {"The stats of {0} were already added.", "Las estadísticas de {0} ya se añadieron.", "Les statistiques de {0} ont déjà été ajoutées.", "Die Statistiken von {0} wurden schon hinzugefügt.", "As estatísticas de {0} já foram adicionadas.", "Статистика {0} уже добавлена."},
    {"Password of {0} on this computer", "Contraseña de {0} en este ordenador", "Mot de passe de {0} sur cet ordinateur", "Passwort von {0} auf diesem Computer", "Senha de {0} neste computador", "Пароль {0} на этом компьютере"},
    {"Added the stats of {0} to your online account.", "Se añadieron las estadísticas de {0} a tu cuenta en línea.", "Statistiques de {0} ajoutées à votre compte en ligne.", "Die Statistiken von {0} wurden deinem Online-Konto hinzugefügt.", "As estatísticas de {0} foram adicionadas à sua conta online.", "Статистика {0} добавлена в онлайн-аккаунт."},
    {"Log in to keep your stats (online: {0})", "Inicia sesión para guardar tus estadísticas (en línea: {0})", "Connectez-vous pour garder vos statistiques (en ligne : {0})", "Melde dich an, um deine Statistiken zu behalten (online: {0})", "Entre para guardar suas estatísticas (online: {0})", "Войдите, чтобы сохранять статистику (онлайн: {0})"},
    {"Password (at least 8 characters)", "Contraseña (al menos 8 caracteres)", "Mot de passe (au moins 8 caractères)", "Passwort (mindestens 8 Zeichen)", "Senha (pelo menos 8 caracteres)", "Пароль (не короче 8 символов)"},
    {"Connecting to {0}...", "Conectando con {0}...", "Connexion à {0}...", "Verbinde mit {0}...", "Conectando a {0}...", "Подключение к {0}..."},
    {"This computer has an account called {0}. Add its stats to your online account?", "Este ordenador tiene una cuenta llamada {0}. ¿Añadir sus estadísticas a tu cuenta en línea?", "Cet ordinateur a un compte nommé {0}. Ajouter ses statistiques à votre compte en ligne ?", "Dieser Computer hat ein Konto namens {0}. Seine Statistiken zu deinem Online-Konto hinzufügen?", "Este computador tem uma conta chamada {0}. Adicionar as estatísticas dela à sua conta online?", "На этом компьютере есть аккаунт {0}. Добавить его статистику в онлайн-аккаунт?"},
    {"Yes", "Sí", "Oui", "Ja", "Sim", "Да"},
    {"No", "No", "Non", "Nein", "Não", "Нет"},
    {"The online server can't be reached. Use an account on this computer instead?", "No se puede conectar con el servidor en línea. ¿Usar una cuenta de este ordenador?", "Le serveur en ligne est injoignable. Utiliser plutôt un compte de cet ordinateur ?", "Der Online-Server ist nicht erreichbar. Stattdessen ein Konto auf diesem Computer verwenden?", "Não foi possível acessar o servidor online. Usar uma conta deste computador?", "Онлайн-сервер недоступен. Использовать аккаунт на этом компьютере?"},
    {"Account: {0} (online, {1})", "Cuenta: {0} (en línea, {1})", "Compte : {0} (en ligne, {1})", "Konto: {0} (online, {1})", "Conta: {0} (online, {1})", "Аккаунт: {0} (онлайн, {1})"},
    {"Add stats from this computer", "Añadir estadísticas de este ordenador", "Ajouter les statistiques de cet ordinateur", "Statistiken von diesem Computer hinzufügen", "Adicionar estatísticas deste computador", "Добавить статистику с этого компьютера"},
    {"Loading your stats...", "Cargando tus estadísticas...", "Chargement de vos statistiques...", "Lade deine Statistiken...", "Carregando suas estatísticas...", "Загрузка статистики..."},
    {"Saving...", "Guardando...", "Enregistrement...", "Speichere...", "Salvando...", "Сохранение..."},
    {"Deleting...", "Eliminando...", "Suppression...", "Lösche...", "Excluindo...", "Удаление..."},
    {"Online server: like https://game.example.com, or 192.168.1.20:7350 at home (empty: off)", "Servidor en línea: p. ej. https://game.example.com, o 192.168.1.20:7350 en casa (vacío: desactivado)", "Serveur en ligne : ex. https://game.example.com, ou 192.168.1.20:7350 à la maison (vide : désactivé)", "Online-Server: z. B. https://game.example.com oder 192.168.1.20:7350 zu Hause (leer: aus)", "Servidor online: ex. https://game.example.com, ou 192.168.1.20:7350 em casa (vazio: desligado)", "Онлайн-сервер: напр. https://game.example.com или 192.168.1.20:7350 дома (пусто: выкл.)"},
    {"Server key (the server's socket.server_key)", "Clave del servidor (socket.server_key del servidor)", "Clé du serveur (socket.server_key du serveur)", "Serverschlüssel (socket.server_key des Servers)", "Chave do servidor (socket.server_key do servidor)", "Ключ сервера (socket.server_key на сервере)"},
    {"Online accounts now use {0}. Log in to use them.", "Las cuentas en línea ahora usan {0}. Inicia sesión para usarlas.", "Les comptes en ligne utilisent maintenant {0}. Connectez-vous pour les utiliser.", "Online-Konten nutzen jetzt {0}. Melde dich an, um sie zu verwenden.", "As contas online agora usam {0}. Entre para usá-las.", "Онлайн-аккаунты теперь используют {0}. Войдите, чтобы ими пользоваться."},
    {"Online accounts are off.", "Las cuentas en línea están desactivadas.", "Les comptes en ligne sont désactivés.", "Online-Konten sind aus.", "As contas online estão desligadas.", "Онлайн-аккаунты выключены."},
    {"Online server", "Servidor en línea", "Serveur en ligne", "Online-Server", "Servidor online", "Онлайн-сервер"},
    {"signed in online as {0}", "conectado en línea como {0}", "connecté en ligne en tant que {0}", "online angemeldet als {0}", "conectado online como {0}", "онлайн-вход: {0}"},
    // Stay logged in, export and import
    {"Stay logged in on this computer?", "¿Mantener la sesión iniciada en este ordenador?", "Rester connecté sur cet ordinateur ?", "Auf diesem Computer angemeldet bleiben?", "Manter a sessão neste computador?", "Оставаться в системе на этом компьютере?"},
    {"the game logs you in when it starts", "el juego inicia tu sesión al arrancar", "le jeu vous connecte au démarrage", "das Spiel meldet dich beim Start an", "o jogo entra na sua conta ao iniciar", "игра войдёт сама при запуске"},
    {"ask for the password every time", "pedir la contraseña cada vez", "demander le mot de passe à chaque fois", "jedes Mal nach dem Passwort fragen", "pedir a senha sempre", "спрашивать пароль каждый раз"},
    {"Stay logged in", "Mantener la sesión", "Rester connecté", "Angemeldet bleiben", "Manter a sessão", "Оставаться в системе"},
    {"Logging in to {0}...", "Iniciando sesión en {0}...", "Connexion à {0}...", "Anmeldung bei {0}...", "Entrando em {0}...", "Вход на {0}..."},
    {"Could not log you in: {0}", "No se pudo iniciar tu sesión: {0}", "Connexion impossible : {0}", "Anmeldung fehlgeschlagen: {0}", "Não foi possível entrar: {0}", "Не удалось войти: {0}"},
    {"Could not reach the online server {0}", "No se pudo contactar con el servidor en línea {0}", "Le serveur en ligne {0} est injoignable", "Der Online-Server {0} ist nicht erreichbar", "Não foi possível alcançar o servidor online {0}", "Онлайн-сервер {0} недоступен"},
    {"Export to a file", "Exportar a un archivo", "Exporter dans un fichier", "In eine Datei exportieren", "Exportar para um arquivo", "Экспорт в файл"},
    {"Add stats from a file", "Añadir estadísticas desde un archivo", "Ajouter les stats d'un fichier", "Statistiken aus einer Datei hinzufügen", "Adicionar estatísticas de um arquivo", "Добавить статистику из файла"},
    {"Import an account from a file", "Importar una cuenta desde un archivo", "Importer un compte depuis un fichier", "Konto aus einer Datei importieren", "Importar uma conta de um arquivo", "Импорт аккаунта из файла"},
    {"exported from another computer", "exportada desde otro ordenador", "exporté depuis un autre ordinateur", "von einem anderen Computer exportiert", "exportada de outro computador", "экспорт с другого компьютера"},
    {"That file is not a Martian Seas account file.", "Ese archivo no es una cuenta de Martian Seas.", "Ce fichier n'est pas un compte Martian Seas.", "Diese Datei ist keine Martian-Seas-Kontodatei.", "Esse arquivo não é uma conta do Martian Seas.", "Это не файл аккаунта Martian Seas."},
    {"your downloads, as {0}", "tus descargas, como {0}", "vos téléchargements, sous le nom {0}", "deine Downloads, als {0}", "seus downloads, como {0}", "загрузки, файл {0}"},
    {"Choose a Martian Seas account file (.msacct)", "Elige un archivo de cuenta de Martian Seas (.msacct)", "Choisissez un fichier de compte Martian Seas (.msacct)", "Wähle eine Martian-Seas-Kontodatei (.msacct)", "Escolha um arquivo de conta do Martian Seas (.msacct)", "Выберите файл аккаунта Martian Seas (.msacct)"},
    {"Choose an account file (.msacct)", "Elige un archivo de cuenta (.msacct)", "Choisissez un fichier de compte (.msacct)", "Wähle eine Kontodatei (.msacct)", "Escolha um arquivo de conta (.msacct)", "Выберите файл аккаунта (.msacct)"},
    {"Type the file's path", "Escribir la ruta del archivo", "Taper le chemin du fichier", "Dateipfad eingeben", "Digitar o caminho do arquivo", "Ввести путь к файлу"},
    {"Path of the account file", "Ruta del archivo de cuenta", "Chemin du fichier de compte", "Pfad der Kontodatei", "Caminho do arquivo de conta", "Путь к файлу аккаунта"},
    {"Account exported", "Cuenta exportada", "Compte exporté", "Konto exportiert", "Conta exportada", "Аккаунт экспортирован"},
    {"Stats exported", "Estadísticas exportadas", "Stats exportées", "Statistiken exportiert", "Estatísticas exportadas", "Статистика экспортирована"},
    {"Saved to {0}", "Guardado en {0}", "Enregistré dans {0}", "Gespeichert unter {0}", "Salvo em {0}", "Сохранено: {0}"},
    {"On the other computer: Log in -> Import an account from a file.", "En el otro ordenador: Iniciar sesión -> Importar una cuenta desde un archivo.", "Sur l'autre ordinateur : Connexion -> Importer un compte depuis un fichier.", "Auf dem anderen Computer: Anmelden -> Konto aus einer Datei importieren.", "No outro computador: Entrar -> Importar uma conta de um arquivo.", "На другом компьютере: Войти -> Импорт аккаунта из файла."},
    {"It opens with the same password. Keep the file private.", "Se abre con la misma contraseña. No compartas el archivo.", "Il s'ouvre avec le même mot de passe. Gardez le fichier privé.", "Es öffnet sich mit demselben Passwort. Gib die Datei nicht weiter.", "Abre com a mesma senha. Não compartilhe o arquivo.", "Пароль тот же. Не передавайте файл другим."},
    {"Import it as an account on a computer that can't reach the server,", "Impórtalo como cuenta en un ordenador sin acceso al servidor,", "Importez-le comme compte sur un ordinateur sans accès au serveur,", "Importiere sie als Konto auf einem Computer ohne Serverzugang,", "Importe como conta num computador sem acesso ao servidor,", "Импортируйте как аккаунт на компьютере без доступа к серверу"},
    {"or add it to an account on another online server.", "o añádelo a una cuenta de otro servidor en línea.", "ou ajoutez-le à un compte sur un autre serveur en ligne.", "oder füge sie einem Konto auf einem anderen Online-Server hinzu.", "ou adicione a uma conta em outro servidor online.", "или добавьте к аккаунту на другом онлайн-сервере."},
    {"Password of {0}", "Contraseña de {0}", "Mot de passe de {0}", "Passwort von {0}", "Senha de {0}", "Пароль {0}"},
    {"Pick a password for {0} on this computer", "Elige una contraseña para {0} en este ordenador", "Choisissez un mot de passe pour {0} sur cet ordinateur", "Wähle ein Passwort für {0} auf diesem Computer", "Escolha uma senha para {0} neste computador", "Придумайте пароль для {0} на этом компьютере"},
    {"Updated {0} with the stats from the file.", "{0} actualizada con las estadísticas del archivo.", "{0} mis à jour avec les stats du fichier.", "{0} mit den Statistiken aus der Datei aktualisiert.", "{0} atualizada com as estatísticas do arquivo.", "{0}: статистика из файла добавлена."},
    {"Imported {0}. Welcome back!", "{0} importada. ¡Bienvenido de nuevo!", "{0} importé. Bon retour !", "{0} importiert. Willkommen zurück!", "{0} importada. Bem-vindo de volta!", "{0} импортирован. С возвращением!"},
    {"Those stats came from this account: they are already in it.", "Esas estadísticas salieron de esta cuenta: ya están en ella.", "Ces stats viennent de ce compte : elles y sont déjà.", "Diese Statistiken stammen aus diesem Konto: sie sind schon drin.", "Essas estatísticas vieram desta conta: já estão nela.", "Эта статистика из этого же аккаунта: она уже в нём."},
    {"Add the stats of {0} to your online account?", "¿Añadir las estadísticas de {0} a tu cuenta en línea?", "Ajouter les stats de {0} à votre compte en ligne ?", "Die Statistiken von {0} deinem Online-Konto hinzufügen?", "Adicionar as estatísticas de {0} à sua conta online?", "Добавить статистику {0} к онлайн-аккаунту?"},
    {"Signed in online as {0}", "Conectado en línea como {0}", "Connecté en ligne en tant que {0}", "Online angemeldet als {0}", "Conectado online como {0}", "Онлайн-вход: {0}"},
    // Chat, voice and moderation
    {"Chat and voice", "Chat y voz", "Chat et voix", "Chat und Sprache", "Chat e voz", "Чат и голос"},
    {"Text chat", "Chat de texto", "Chat écrit", "Textchat", "Chat de texto", "Текстовый чат"},
    {"Voice chat", "Chat de voz", "Chat vocal", "Sprachchat", "Chat de voz", "Голосовой чат"},
    {"Voice volume", "Volumen de voz", "Volume des voix", "Lautstärke der Stimmen", "Volume da voz", "Громкость голоса"},
    {"Muted players", "Jugadores silenciados", "Joueurs en sourdine", "Stummgeschaltete Spieler", "Jogadores silenciados", "Заглушённые игроки"},
    {"Muted players (choose to unmute)", "Jugadores silenciados (elige para quitar el silencio)", "Joueurs en sourdine (choisissez pour rétablir le son)", "Stummgeschaltete Spieler (wählen zum Aufheben)", "Jogadores silenciados (escolha para tirar o silêncio)", "Заглушённые игроки (выберите, чтобы вернуть звук)"},
    {"Banned players", "Jugadores expulsados para siempre", "Joueurs bannis", "Gesperrte Spieler", "Jogadores banidos", "Забаненные игроки"},
    {"Banned players (choose to lift the ban)", "Jugadores expulsados (elige para levantar la prohibición)", "Joueurs bannis (choisissez pour lever le bannissement)", "Gesperrte Spieler (wählen zum Entsperren)", "Jogadores banidos (escolha para remover o banimento)", "Забаненные игроки (выберите, чтобы снять бан)"},
    {"You have not muted anyone.", "No has silenciado a nadie.", "Vous n'avez mis personne en sourdine.", "Du hast niemanden stummgeschaltet.", "Você não silenciou ninguém.", "Вы никого не заглушили."},
    {"You have not banned anyone.", "No has expulsado a nadie.", "Vous n'avez banni personne.", "Du hast niemanden gesperrt.", "Você não baniu ninguém.", "Вы никого не забанили."},
    {"Ctrl+T to type in a multiplayer game", "Ctrl+T para escribir en una partida multijugador", "Ctrl+T pour écrire en multijoueur", "Strg+T zum Schreiben im Mehrspieler", "Ctrl+T para escrever no multijogador", "Ctrl+T — писать в сетевой игре"},
    {"Chat (Ctrl+T)", "Chat (Ctrl+T)", "Chat (Ctrl+T)", "Chat (Strg+T)", "Chat (Ctrl+T)", "Чат (Ctrl+T)"},
    // Touch controls
    {"Touch controls", "Controles táctiles", "Commandes tactiles", "Touch-Steuerung", "Controles de toque", "Сенсорное управление"},
    {"Auto", "Automático", "Auto", "Automatisch", "Automático", "Авто"},
    {"On", "Sí", "Oui", "An", "Ligado", "Вкл"},
    {"Off", "No", "Non", "Aus", "Desligado", "Выкл"},
    {"Fire", "Disparar", "Tirer", "Feuer", "Atirar", "Огонь"},
    {"Jump", "Saltar", "Sauter", "Springen", "Pular", "Прыжок"},
    {"Down", "Bajar", "Descendre", "Runter", "Descer", "Вниз"},
    {"Glide", "Planear", "Planer", "Gleiten", "Planar", "Планер"},
    {"Drive", "Conducir", "Conduire", "Fahren", "Dirigir", "Ехать"},
    {"Rover", "Róver", "Rover", "Rover", "Rover", "Ровер"},
    {"Gun", "Arma", "Arme", "Waffe", "Arma", "Оружие"},
    {"Menu", "Menú", "Menu", "Menü", "Menu", "Меню"},
    {"Cam", "Cámara", "Caméra", "Kamera", "Câmera", "Камера"},
    {"Scores", "Puntos", "Scores", "Punkte", "Placar", "Счёт"},
    {"Chat", "Chat", "Chat", "Chat", "Chat", "Чат"},
    {"Talk", "Hablar", "Parler", "Sprechen", "Falar", "Говорить"},
    {"Launch", "Despegar", "Décoller", "Starten", "Decolar", "Взлёт"},
    {"Brake", "Frenar", "Freiner", "Bremsen", "Frear", "Тормоз"},
    {"Boost", "Turbo", "Turbo", "Schub", "Turbo", "Ускорение"},
    {"Move", "Mover", "Bouger", "Laufen", "Mover", "Ход"},
    {"Fly", "Volar", "Voler", "Fliegen", "Voar", "Полёт"},
    {"Shift", "Mayús", "Maj", "Umschalt", "Shift", "Shift"},
    {"Delete", "Borrar", "Effacer", "Löschen", "Apagar", "Стереть"},
    {"Cancel", "Cancelar", "Annuler", "Abbrechen", "Cancelar", "Отмена"},
    {"Space", "Espacio", "Espace", "Leertaste", "Espaço", "Пробел"},
    {"Done", "Listo", "OK", "Fertig", "Pronto", "Готово"},
    {"hold Q to talk in a multiplayer game", "mantén Q para hablar en una partida multijugador", "maintenez Q pour parler en multijoueur", "Q halten zum Sprechen im Mehrspieler", "segure Q para falar no multijogador", "удерживайте Q, чтобы говорить в сетевой игре"},
    {"unmute people you muted", "quita el silencio a quien silenciaste", "rétablir le son des joueurs en sourdine", "Stummschaltung aufheben", "tirar o silêncio de quem você silenciou", "вернуть звук заглушённым"},
    {"people banned from games you host", "personas expulsadas de tus partidas", "joueurs bannis de vos parties", "aus deinen Spielen gesperrte Leute", "pessoas banidas das suas partidas", "кто забанен в ваших играх"},
    {"Players", "Jugadores", "Joueurs", "Spieler", "Jogadores", "Игроки"},
    {"Players: mute, report, kick", "Jugadores: silenciar, denunciar, echar", "Joueurs : sourdine, signaler, expulser", "Spieler: stumm, melden, rauswerfen", "Jogadores: silenciar, denunciar, expulsar", "Игроки: заглушить, пожаловаться, выгнать"},
    {"No other players here yet.", "Todavía no hay otros jugadores.", "Pas encore d'autres joueurs ici.", "Noch keine anderen Spieler hier.", "Ainda não há outros jogadores aqui.", "Других игроков пока нет."},
    {"Mute (chat and voice)", "Silenciar (chat y voz)", "Sourdine (chat et voix)", "Stumm (Chat und Sprache)", "Silenciar (chat e voz)", "Заглушить (чат и голос)"},
    {"Unmute (chat and voice)", "Quitar silencio (chat y voz)", "Rétablir (chat et voix)", "Stumm aufheben (Chat und Sprache)", "Tirar silêncio (chat e voz)", "Вернуть звук (чат и голос)"},
    {"Report", "Denunciar", "Signaler", "Melden", "Denunciar", "Пожаловаться"},
    {"Mute for everyone", "Silenciar para todos", "Sourdine pour tous", "Für alle stummschalten", "Silenciar para todos", "Заглушить для всех"},
    {"Let them talk again (everyone)", "Dejar que vuelva a hablar (todos)", "Lui rendre la parole (tous)", "Wieder sprechen lassen (alle)", "Deixar falar de novo (todos)", "Снова разрешить говорить (всем)"},
    {"Kick", "Echar", "Expulser", "Rauswerfen", "Expulsar", "Выгнать"},
    {"Ban", "Prohibir la entrada", "Bannir", "Sperren", "Banir", "Забанить"},
    {"Report {0} for", "Denunciar a {0} por", "Signaler {0} pour", "{0} melden wegen", "Denunciar {0} por", "Пожаловаться на {0}: причина"},
    {"Cheating", "Trampas", "Triche", "Schummeln", "Trapaça", "Читерство"},
    {"Abusive chat", "Chat ofensivo", "Chat injurieux", "Beleidigender Chat", "Chat ofensivo", "Оскорбления в чате"},
    {"Abusive voice", "Voz ofensiva", "Propos vocaux injurieux", "Beleidigungen per Sprache", "Voz ofensiva", "Оскорбления голосом"},
    {"Offensive name", "Nombre ofensivo", "Nom offensant", "Anstößiger Name", "Nome ofensivo", "Оскорбительное имя"},
    {"Spam", "Spam", "Spam", "Spam", "Spam", "Спам"},
    {"Thanks. {0} was reported; the report is saved on this computer.", "Gracias. Se denunció a {0}; la denuncia se guardó en este ordenador.", "Merci. {0} a été signalé ; le signalement est enregistré sur cet ordinateur.", "Danke. {0} wurde gemeldet; die Meldung ist auf diesem Computer gespeichert.", "Obrigado. {0} foi denunciado; a denúncia foi salva neste computador.", "Спасибо. Жалоба на {0} сохранена на этом компьютере."},
    {"Thanks. {0} was reported to the host.", "Gracias. Se denunció a {0} ante el anfitrión.", "Merci. {0} a été signalé à l'hôte.", "Danke. {0} wurde dem Host gemeldet.", "Obrigado. {0} foi denunciado ao anfitrião.", "Спасибо. Жалоба на {0} отправлена хосту."},
    {"Remove {0} from this game?", "¿Echar a {0} de esta partida?", "Expulser {0} de cette partie ?", "{0} aus diesem Spiel entfernen?", "Remover {0} desta partida?", "Убрать {0} из этой игры?"},
    {"Ban {0} from your games?", "¿Prohibir a {0} la entrada a tus partidas?", "Bannir {0} de vos parties ?", "{0} aus deinen Spielen sperren?", "Banir {0} das suas partidas?", "Забанить {0} в ваших играх?"},
    {"muted", "silenciado", "en sourdine", "stumm", "silenciado", "заглушён"},
    {"muted by host", "silenciado por el anfitrión", "en sourdine (hôte)", "vom Host stummgeschaltet", "silenciado pelo anfitrião", "заглушён хостом"},
    {"{0} was muted by the host.", "El anfitrión silenció a {0}.", "{0} a été mis en sourdine par l'hôte.", "{0} wurde vom Host stummgeschaltet.", "{0} foi silenciado pelo anfitrião.", "Хост заглушил {0}."},
    {"{0} can talk again.", "{0} puede volver a hablar.", "{0} peut de nouveau parler.", "{0} darf wieder sprechen.", "{0} pode falar de novo.", "{0} снова может говорить."},
    {"{0} was removed by the host.", "El anfitrión echó a {0}.", "{0} a été expulsé par l'hôte.", "{0} wurde vom Host entfernt.", "{0} foi removido pelo anfitrião.", "Хост выгнал {0}."},
    {"{0} was banned by the host.", "El anfitrión prohibió la entrada a {0}.", "{0} a été banni par l'hôte.", "{0} wurde vom Host gesperrt.", "{0} foi banido pelo anfitrião.", "Хост забанил {0}."},
    {"The host has muted you.", "El anfitrión te ha silenciado.", "L'hôte vous a mis en sourdine.", "Der Host hat dich stummgeschaltet.", "O anfitrião silenciou você.", "Хост вас заглушил."},
    {"Slow down: wait a moment before sending more.", "Más despacio: espera un momento antes de enviar más.", "Doucement : attendez un peu avant d'envoyer plus.", "Langsamer: warte kurz, bevor du mehr sendest.", "Calma: espere um pouco antes de enviar mais.", "Помедленнее: подождите немного."},
    {"The host removed you from the game.", "El anfitrión te echó de la partida.", "L'hôte vous a expulsé de la partie.", "Der Host hat dich aus dem Spiel entfernt.", "O anfitrião removeu você da partida.", "Хост убрал вас из игры."},
    {"The host banned you from their games.", "El anfitrión te prohibió la entrada a sus partidas.", "L'hôte vous a banni de ses parties.", "Der Host hat dich aus seinen Spielen gesperrt.", "O anfitrião baniu você das partidas dele.", "Хост забанил вас в своих играх."},
    {"You are banned from this game.", "Tienes prohibida la entrada a esta partida.", "Vous êtes banni de cette partie.", "Du bist in diesem Spiel gesperrt.", "Você está banido desta partida.", "Вы забанены в этой игре."},
    {"This account is banned from the online server.", "Esta cuenta está bloqueada en el servidor en línea.", "Ce compte est banni du serveur en ligne.", "Dieses Konto ist auf dem Online-Server gesperrt.", "Esta conta está banida do servidor online.", "Этот аккаунт заблокирован на онлайн-сервере."},
    {"That name is not allowed. Pick another.", "Ese nombre no está permitido. Elige otro.", "Ce nom n'est pas autorisé. Choisissez-en un autre.", "Dieser Name ist nicht erlaubt. Wähle einen anderen.", "Esse nome não é permitido. Escolha outro.", "Это имя недопустимо. Выберите другое."},
    {"Say:", "Decir:", "Dire :", "Sagen:", "Dizer:", "Сказать:"},
    {"Talking...", "Hablando...", "Vous parlez...", "Sprichst...", "Falando...", "Говорите..."},
    {"Talking: {0}", "Hablando: {0}", "Parle : {0}", "Spricht: {0}", "Falando: {0}", "Говорит: {0}"},
    {"Ctrl+T chat  Q talk", "Ctrl+T chat  Q hablar", "Ctrl+T chat  Q parler", "Strg+T Chat  Q sprechen", "Ctrl+T chat  Q falar", "Ctrl+T чат  Q говорить"},
    // Which kind of account
    {"Log in online", "Iniciar sesión en línea", "Connexion en ligne", "Online anmelden", "Entrar online", "Войти онлайн"},
    {"Create an online account", "Crear una cuenta en línea", "Créer un compte en ligne", "Online-Konto erstellen", "Criar uma conta online", "Создать онлайн-аккаунт"},
    {"Log in on this computer", "Iniciar sesión en este ordenador", "Connexion sur cet ordinateur", "Auf diesem Computer anmelden", "Entrar neste computador", "Войти на этом компьютере"},
    {"Create an account on this computer", "Crear una cuenta en este ordenador", "Créer un compte sur cet ordinateur", "Konto auf diesem Computer erstellen", "Criar uma conta neste computador", "Создать аккаунт на этом компьютере"},
    {"stats kept on {0}", "estadísticas guardadas en {0}", "stats gardées sur {0}", "Statistiken auf {0}", "estatísticas salvas em {0}", "статистика хранится на {0}"},
    {"stats kept on this computer only", "estadísticas solo en este ordenador", "stats sur cet ordinateur uniquement", "Statistiken nur auf diesem Computer", "estatísticas só neste computador", "статистика только на этом компьютере"},
    {"accounts are kept on this computer", "las cuentas se guardan en este ordenador", "les comptes sont gardés sur cet ordinateur", "Konten werden auf diesem Computer gespeichert", "as contas ficam neste computador", "аккаунты хранятся на этом компьютере"},    // Other worlds
    {"grey dust and craters - and you weigh almost nothing", "polvo gris y cráteres, y casi no pesas nada", "poussière grise et cratères, et vous ne pesez presque rien", "grauer Staub und Krater - und du wiegst fast nichts", "poeira cinza e crateras, e você quase não pesa nada", "серая пыль и кратеры, а вы почти ничего не весите"},
    {"ice plains and frozen ridges", "llanuras de hielo y crestas heladas", "plaines de glace et crêtes gelées", "Eisebenen und gefrorene Grate", "planícies de gelo e cristas congeladas", "ледяные равнины и замёрзшие гребни"},
    {"black basalt over glowing cracks", "basalto negro sobre grietas incandescentes", "basalte noir sur des fissures rougeoyantes", "schwarzer Basalt über glühenden Rissen", "basalto negro sobre fendas incandescentes", "чёрный базальт над светящимися трещинами"},
    {"a shoreline under a blue-green sky", "una costa bajo un cielo verdiazul", "un rivage sous un ciel bleu-vert", "eine Küste unter blaugrünem Himmel", "um litoral sob um céu verde-azulado", "берег под сине-зелёным небом"},
    {"bare rock under a strange sky", "roca desnuda bajo un cielo extraño", "roche nue sous un ciel étrange", "nackter Fels unter einem fremden Himmel", "rocha nua sob um céu estranho", "голые скалы под странным небом"},
    {"Phobos - the moon of Mars", "Fobos, la luna de Marte", "Phobos, la lune de Mars", "Phobos - der Mond des Mars", "Fobos, a lua de Marte", "Фобос - спутник Марса"},
    {"A rocky world", "Un mundo rocoso", "Un monde rocheux", "Eine Felsenwelt", "Um mundo rochoso", "Каменистый мир"},
    {"A frozen world", "Un mundo helado", "Un monde gelé", "Eine gefrorene Welt", "Um mundo congelado", "Ледяной мир"},
    {"A volcanic world", "Un mundo volcánico", "Un monde volcanique", "Eine Vulkanwelt", "Um mundo vulcânico", "Вулканический мир"},
    {"A world of shallow seas", "Un mundo de mares poco profundos", "Un monde de mers peu profondes", "Eine Welt seichter Meere", "Um mundo de mares rasos", "Мир мелких морей"},
    {"tiny gravity, Mars hangs in the sky", "gravedad mínima, Marte cuelga en el cielo", "gravité minuscule, Mars suspendue dans le ciel", "winzige Schwerkraft, der Mars hängt am Himmel", "gravidade mínima, Marte paira no céu", "крошечная гравитация, Марс висит в небе"},
    {"{0} - gravity {1}x Mars", "{0} - gravedad {1}x Marte", "{0} - gravité {1}x Mars", "{0} - Schwerkraft {1}x Mars", "{0} - gravidade {1}x Marte", "{0} - гравитация {1}x Марса"},
    {"Which world?", "¿Qué mundo?", "Quel monde ?", "Welche Welt?", "Qual mundo?", "Какой мир?"},
    {"Another world...", "Otro mundo...", "Un autre monde...", "Eine andere Welt...", "Outro mundo...", "Другой мир..."},
    {"Phobos, or a planet from beyond Mars", "Fobos, o un planeta más allá de Marte", "Phobos, ou une planète au-delà de Mars", "Phobos oder ein Planet jenseits des Mars", "Fobos, ou um planeta além de Marte", "Фобос или планета за Марсом"},
    {"Landing on {0}...", "Aterrizando en {0}...", "Atterrissage sur {0}...", "Landung auf {0}...", "Pousando em {0}...", "Посадка на {0}..."},
    {"Touchdown on {0}!", "¡Aterrizaje en {0}!", "Posé sur {0} !", "Gelandet auf {0}!", "Pouso em {0}!", "Посадка на {0}!"},
    {"Touchdown on {0}.", "Aterrizaje en {0}.", "Posé sur {0}.", "Gelandet auf {0}.", "Pouso em {0}.", "Посадка на {0}."},
    {"Hard landing on {0}!", "¡Aterrizaje forzoso en {0}!", "Atterrissage brutal sur {0} !", "Harte Landung auf {0}!", "Pouso forçado em {0}!", "Жёсткая посадка на {0}!"},
    {"{0} is a gas giant - there's no ground to land on!", "{0} es un gigante gaseoso: ¡no hay suelo donde aterrizar!", "{0} est une géante gazeuse : pas de sol où se poser !", "{0} ist ein Gasriese - da gibt es keinen Boden zum Landen!", "{0} é um gigante gasoso: não há chão para pousar!", "{0} - газовый гигант: здесь негде приземлиться!"},
    {"Explore {0}", "Explorar {0}", "Explorer {0}", "{0} erkunden", "Explorar {0}", "Исследовать {0}"},
    {"Day {0}", "Día {0}", "Jour {0}", "Tag {0}", "Dia {0}", "День {0}"},
    {"Mouse steer  W/S thrust  Shift boost  A/D turn  Space brake  Alt drift  V camera  Esc menu    Fly into a planet or moon to land", "Ratón dirigir  W/S empuje  Shift turbo  A/D girar  Espacio frenar  Alt derrapar  V cámara  Esc menú    Vuela hacia un planeta o una luna para aterrizar", "Souris diriger  W/S poussée  Maj boost  A/D tourner  Espace freiner  Alt dérive  V caméra  Échap menu    Foncez sur une planète ou une lune pour atterrir", "Maus steuern  W/S Schub  Umschalt Boost  A/D drehen  Leertaste bremsen  Alt driften  V Kamera  Esc Menü    Zum Landen auf einen Planeten oder Mond zufliegen", "Mouse guiar  W/S empuxo  Shift turbo  A/D virar  Espaço frear  Alt derivar  V câmera  Esc menu    Voe até um planeta ou lua para pousar", "Мышь руль  W/S тяга  Shift ускорение  A/D поворот  Пробел тормоз  Alt дрейф  V камера  Esc меню    Летите к планете или луне, чтобы сесть"},
    // The doomsday rocket
    {"A giant rocket is lifting off on the horizon!", "¡Un cohete gigante despega en el horizonte!", "Une fusée géante décolle à l'horizon !", "Am Horizont hebt eine Riesenrakete ab!", "Um foguete gigante está decolando no horizonte!", "На горизонте взлетает гигантская ракета!"},
    {"The rocket is wobbling... that doesn't look right.", "El cohete se tambalea... eso no pinta bien.", "La fusée vacille... ça ne présage rien de bon.", "Die Rakete schlingert... das sieht nicht gut aus.", "O foguete está balançando... isso não parece certo.", "Ракета раскачивается... что-то не так."},
    {"The rocket exploded! Mars is breaking apart!", "¡El cohete explotó! ¡Marte se está partiendo!", "La fusée a explosé ! Mars se disloque !", "Die Rakete ist explodiert! Der Mars bricht auseinander!", "O foguete explodiu! Marte está se partindo!", "Ракета взорвалась! Марс раскалывается!"},
    {"The ground is splitting open - hold on!", "¡El suelo se abre, agárrate!", "Le sol se fend, accrochez-vous !", "Der Boden reißt auf - festhalten!", "O chão está se abrindo, segure firme!", "Земля раскалывается - держитесь!"},
    {"{0} was flattened by a falling piece of rocket", "A {0} lo aplastó un trozo de cohete", "{0} a été écrasé par un débris de fusée", "{0} wurde von einem Raketentrümmer platt gemacht", "{0} foi esmagado por um pedaço do foguete", "{0} раздавлен обломком ракеты"},
    {"Mars has been destroyed!", "¡Marte ha sido destruido!", "Mars a été détruite !", "Der Mars wurde zerstört!", "Marte foi destruído!", "Марс уничтожен!"},
    {"Mars was destroyed - nobody wins! A new Mars forms...", "Marte fue destruido: ¡nadie gana! Se forma un nuevo Marte...", "Mars a été détruite : personne ne gagne ! Une nouvelle Mars se forme...", "Der Mars wurde zerstört - niemand gewinnt! Ein neuer Mars entsteht...", "Marte foi destruído: ninguém vence! Um novo Marte se forma...", "Марс уничтожен - никто не победил! Рождается новый Марс..."},
    {"Mars is rubble - there is nowhere to land.", "Marte es escombros: no hay dónde aterrizar.", "Mars n'est que débris : impossible de se poser.", "Der Mars ist nur noch Geröll - hier kann man nicht landen.", "Marte virou escombros: não há onde pousar.", "От Марса остались обломки - садиться некуда."},
    {"A giant rocket is lifting off from Mars!", "¡Un cohete gigante despega de Marte!", "Une fusée géante décolle de Mars !", "Vom Mars hebt eine Riesenrakete ab!", "Um foguete gigante está decolando de Marte!", "С Марса взлетает гигантская ракета!"},
    {"The rocket exploded - Mars is breaking apart!", "El cohete explotó: ¡Marte se está partiendo!", "La fusée a explosé : Mars se disloque !", "Die Rakete ist explodiert - der Mars bricht auseinander!", "O foguete explodiu: Marte está se partindo!", "Ракета взорвалась - Марс раскалывается!"},
    {"Your lander blasted off just in time. Mars is gone...", "Tu módulo despegó justo a tiempo. Marte ya no existe...", "Votre module a décollé juste à temps. Mars n'est plus...", "Deine Landefähre ist gerade noch rechtzeitig gestartet. Der Mars ist fort...", "Seu módulo decolou bem a tempo. Marte se foi...", "Ваш модуль взлетел в последний момент. Марса больше нет..."},
    {"Doomsday rocket", "Cohete del juicio final", "Fusée de l'apocalypse", "Weltuntergangsrakete", "Foguete do juízo final", "Ракета судного дня"},
    {"never", "nunca", "jamais", "nie", "nunca", "никогда"},
    {"sometimes", "a veces", "parfois", "manchmal", "às vezes", "иногда"},
    {"Fly into a planet or moon to land", "Vuela hacia un planeta o una luna para aterrizar", "Foncez sur une planète ou une lune pour atterrir", "Flieg in einen Planeten oder Mond, um zu landen", "Voe até um planeta ou lua para pousar", "Летите к планете или луне, чтобы сесть"},
    {"SHIELD", "ESCUDO", "BOUCLIER", "SCHILD", "ESCUDO", "ЩИТ"},
    {"SPEED", "VELOCIDAD", "VITESSE", "TEMPO", "VELOCIDADE", "СКОРОСТЬ"},
    {"M  close the map", "M  cerrar el mapa", "M  fermer la carte", "M  Karte schließen", "M  fechar o mapa", "M  закрыть карту"},
    {"Melee", "Cuerpo a cuerpo", "Mêlée", "Nahkampf", "Corpo a corpo", "Ближний бой"},
    {"Grenade", "Granada", "Grenade", "Granate", "Granada", "Граната"},
    {"GRENADES", "GRANADAS", "GRENADES", "GRANATEN", "GRANADAS", "ГРАНАТЫ"},
    {"{0} knocked out {1}", "{0} noqueó a {1}", "{0} a assommé {1}", "{0} hat {1} umgehauen", "{0} nocauteou {1}", "{0} вырубил {1}"},
    {"{0} blew up {1}", "{0} hizo volar a {1}", "{0} a fait sauter {1}", "{0} hat {1} gesprengt", "{0} explodiu {1}", "{0} подорвал {1}"},
    {"Add it to an online account I already have", "Añadirla a una cuenta en línea que ya tengo", "L'ajouter à un compte en ligne existant", "Zu einem vorhandenen Online-Konto hinzufügen", "Adicionar a uma conta online que já tenho", "Добавить в мой существующий онлайн-аккаунт"},
    {"Bob Gun", "Pistola Bob", "Pistolet Bob", "Bob-Knarre", "Arma Bob", "Пушка Боба"},
    {"Bought {0}!", "¡Compraste {0}!", "{0} acheté !", "{0} gekauft!", "Comprou {0}!", "Куплено: {0}!"},
    {"Chrome", "Cromo", "Chrome", "Chrom", "Cromo", "Хром"},
    {"Delete it from this computer", "Borrarla de este ordenador", "La supprimer de cet ordinateur", "Von diesem Computer löschen", "Apagar deste computador", "Удалить с этого компьютера"},
    {"Dune Tan", "Duna arena", "Sable des dunes", "Dünenbeige", "Duna areia", "Песчаный"},
    {"EQUIPPED", "EQUIPADO", "ÉQUIPÉ", "AUSGERÜSTET", "EQUIPADO", "НАДЕТО"},
    {"Earn coins: 10 a knockout, 15 a match, 50 a win, 20 a discovery, 1 a minute", "Gana monedas: 10 por derribo, 15 por partida, 50 por victoria, 20 por hallazgo, 1 por minuto", "Gagnez des pièces : 10 par K.O., 15 par partie, 50 par victoire, 20 par découverte, 1 par minute", "Münzen verdienen: 10 pro K.o., 15 pro Match, 50 pro Sieg, 20 pro Fund, 1 pro Minute", "Ganhe moedas: 10 por abate, 15 por partida, 50 por vitória, 20 por descoberta, 1 por minuto", "Монеты: 10 за нокаут, 15 за матч, 50 за победу, 20 за находку, 1 в минуту"},
    {"Enter: buy for {0} coins", "Enter: comprar por {0} monedas", "Entrée : acheter pour {0} pièces", "Enter: für {0} Münzen kaufen", "Enter: comprar por {0} moedas", "Enter: купить за {0} монет"},
    {"Enter: wear it", "Enter: ponértelo", "Entrée : le porter", "Enter: anziehen", "Enter: vestir", "Enter: надеть"},
    {"Enter: start with it", "Enter: empezar con ella", "Entrée : commencer avec", "Enter: damit starten", "Enter: começar com ela", "Enter: начинать с ним"},
    {"Glacier Blue", "Azul glaciar", "Bleu glacier", "Gletscherblau", "Azul glaciar", "Ледниковый синий"},
    {"Jezero Green", "Verde Jezero", "Vert Jezero", "Jezero-Grün", "Verde Jezero", "Зелёный Езеро"},
    {"Keep it", "Conservarla", "La garder", "Behalten", "Manter", "Оставить"},
    {"Loading your coins...", "Cargando tus monedas...", "Chargement de vos pièces...", "Lade deine Münzen...", "Carregando suas moedas...", "Загрузка монет..."},
    {"Log in to use the shop: guests keep nothing.", "Inicia sesión para usar la tienda: los invitados no guardan nada.", "Connectez-vous pour utiliser la boutique : les invités ne gardent rien.", "Melde dich an, um den Shop zu nutzen: Gäste behalten nichts.", "Entre para usar a loja: convidados não guardam nada.", "Войдите, чтобы пользоваться магазином: гости ничего не сохраняют."},
    {"Make an online account called {0}", "Crear una cuenta en línea llamada {0}", "Créer un compte en ligne nommé {0}", "Online-Konto namens {0} anlegen", "Criar uma conta online chamada {0}", "Создать онлайн-аккаунт {0}"},
    {"Move to the cloud", "Mover a la nube", "Déplacer vers le cloud", "In die Cloud verschieben", "Mover para a nuvem", "Перенести в облако"},
    {"Move {0} to {1}", "Mover {0} a {1}", "Déplacer {0} vers {1}", "{0} nach {1} verschieben", "Mover {0} para {1}", "Перенести {0} на {1}"},
    {"Moved {0} to {1}.", "{0} se movió a {1}.", "{0} déplacé vers {1}.", "{0} wurde nach {1} verschoben.", "{0} foi movida para {1}.", "{0} перенесён на {1}."},
    {"Nebula Purple", "Púrpura nebulosa", "Violet nébuleuse", "Nebelviolett", "Roxo nebulosa", "Туманность"},
    {"No online server is set", "No hay servidor en línea", "Aucun serveur en ligne défini", "Kein Online-Server eingestellt", "Nenhum servidor online definido", "Онлайн-сервер не задан"},
    {"No, pick a new one", "No, elegir otra", "Non, en choisir un autre", "Nein, ein neues wählen", "Não, escolher outra", "Нет, выбрать новый"},
    {"OWNED", "TUYO", "POSSÉDÉ", "GEKAUFT", "SEU", "КУПЛЕНО"},
    {"Olympus Gold", "Oro Olimpo", "Or Olympe", "Olympus-Gold", "Ouro Olimpo", "Золото Олимпа"},
    {"Online account name", "Nombre de la cuenta en línea", "Nom du compte en ligne", "Name des Online-Kontos", "Nome da conta online", "Имя онлайн-аккаунта"},
    {"Online passwords need at least 8 characters: pick a new one.", "Las contraseñas en línea necesitan al menos 8 caracteres: elige otra.", "Les mots de passe en ligne font au moins 8 caractères : choisissez-en un autre.", "Online-Passwörter brauchen mindestens 8 Zeichen: wähle ein neues.", "Senhas online precisam de pelo menos 8 caracteres: escolha outra.", "Онлайн-пароль — не меньше 8 символов: выберите новый."},
    {"Phobos Black", "Negro Fobos", "Noir Phobos", "Phobos-Schwarz", "Preto Fobos", "Чёрный Фобос"},
    {"Plain suit", "Traje simple", "Combinaison simple", "Einfacher Anzug", "Traje simples", "Обычный скафандр"},
    {"Rust Red", "Rojo óxido", "Rouge rouille", "Rostrot", "Vermelho ferrugem", "Ржаво-красный"},
    {"SHOP", "TIENDA", "BOUTIQUE", "SHOP", "LOJA", "МАГАЗИН"},
    {"Settings -> Online server: enter the address of a Nakama server first.", "Ajustes -> Servidor en línea: primero escribe la dirección de un servidor Nakama.", "Paramètres -> Serveur en ligne : saisissez d'abord l'adresse d'un serveur Nakama.", "Einstellungen -> Online-Server: zuerst die Adresse eines Nakama-Servers eingeben.", "Configurações -> Servidor online: primeiro digite o endereço de um servidor Nakama.", "Настройки -> Онлайн-сервер: сначала введите адрес сервера Nakama."},
    {"Shop", "Tienda", "Boutique", "Shop", "Loja", "Магазин"},
    {"Suits", "Trajes", "Combinaisons", "Anzüge", "Trajes", "Скафандры"},
    {"Tab: switch", "Tab: cambiar", "Tab : changer", "Tab: wechseln", "Tab: trocar", "Tab: переключить"},
    {"Use the same password online?", "¿Usar la misma contraseña en línea?", "Utiliser le même mot de passe en ligne ?", "Dasselbe Passwort online verwenden?", "Usar a mesma senha online?", "Использовать тот же пароль онлайн?"},
    {"Weapons", "Armas", "Armes", "Waffen", "Armas", "Оружие"},
    {"You need {0} more coins. Earn them by playing.", "Te faltan {0} monedas. Gánalas jugando.", "Il vous manque {0} pièces. Gagnez-les en jouant.", "Dir fehlen {0} Münzen. Verdiene sie beim Spielen.", "Faltam {0} moedas. Ganhe jogando.", "Не хватает {0} монет. Заработайте их в игре."},
    {"as a backup; it won't be added twice", "como copia; no se sumará dos veces", "en sauvegarde ; il ne sera pas ajouté deux fois", "als Sicherung; wird nicht doppelt gezählt", "como cópia; não será somada duas vezes", "как резерв; дважды не добавится"},
    {"coins", "monedas", "pièces", "Münzen", "moedas", "монет"},
    {"Coins", "Monedas", "Pièces", "Münzen", "Moedas", "Монеты"},
    {"damage", "daño", "dégâts", "Schaden", "dano", "урон"},
    {"everything moves: stats, coins, suits and guns", "se mueve todo: estadísticas, monedas, trajes y armas", "tout part : stats, pièces, combinaisons et armes", "alles zieht um: Statistiken, Münzen, Anzüge, Waffen", "tudo vai: estatísticas, moedas, trajes e armas", "переносится всё: статистика, монеты, скафандры, оружие"},
    {"it lives on the server now", "ahora vive en el servidor", "il est maintenant sur le serveur", "liegt jetzt auf dem Server", "agora fica no servidor", "теперь он на сервере"},
    {"items owned", "objetos", "objets possédés", "Gegenstände", "itens", "предметов"},
    {"its stats and coins are added to that account", "sus estadísticas y monedas se suman a esa cuenta", "ses stats et pièces s'ajoutent à ce compte", "Statistiken und Münzen kommen zu diesem Konto", "estatísticas e moedas somam-se àquela conta", "статистика и монеты добавятся к нему"},
    {"keep it on the online server, for every computer", "guardarla en el servidor, para todos tus ordenadores", "la garder sur le serveur, pour tous vos ordinateurs", "auf dem Server, für jeden Computer", "manter no servidor, para todo computador", "хранить на сервере, для всех компьютеров"},
    {"no gun bought", "sin arma comprada", "aucune arme achetée", "keine Waffe gekauft", "nenhuma arma comprada", "оружие не куплено"},
    {"suits and guns for coins", "trajes y armas por monedas", "combinaisons et armes contre des pièces", "Anzüge und Waffen für Münzen", "trajes e armas por moedas", "скафандры и оружие за монеты"},
    {"suits and guns: log in first", "trajes y armas: inicia sesión", "combinaisons et armes : connectez-vous", "Anzüge und Waffen: erst anmelden", "trajes e armas: entre primeiro", "скафандры и оружие: сначала войдите"},
    {"{0} is now online. Keep the copy on this computer?", "{0} ya está en línea. ¿Conservar la copia en este ordenador?", "{0} est en ligne. Garder la copie sur cet ordinateur ?", "{0} ist jetzt online. Kopie auf diesem Computer behalten?", "{0} agora está online. Manter a cópia neste computador?", "{0} теперь онлайн. Оставить копию на этом компьютере?"},
    {"Parts", "Piezas", "Pièces", "Teile", "Peças", "Детали"},
    {"DESIGN", "DISEÑO", "DESIGN", "DESIGN", "DESIGN", "ДИЗАЙН"},
    {"ON", "SÍ", "OUI", "AN", "LIGADO", "ВКЛ"},
    {"OFF", "NO", "NON", "AUS", "DESLIGADO", "ВЫКЛ"},
    {"Enter: switch it off", "Enter: quitarla", "Entrée : l'enlever", "Enter: ausschalten", "Enter: desligar", "Enter: выключить"},
    {"Enter: switch it on", "Enter: ponerla", "Entrée : la remettre", "Enter: einschalten", "Enter: ligar", "Enter: включить"},
    {"Switch parts of your suit off and on: free, and everyone sees it", "Quita y pon piezas de tu traje: gratis, y todos lo ven", "Enlevez ou remettez des pièces : gratuit, et tout le monde le voit", "Teile des Anzugs ab- und anlegen: gratis, und alle sehen es", "Tire e ponha peças do traje: grátis, e todos veem", "Снимайте и надевайте детали: бесплатно, и все это видят"},
    {"Gold visor", "Visera dorada", "Visière dorée", "Goldvisier", "Viseira dourada", "Золотой визор"},
    {"off: clear glass", "sin ella: cristal claro", "sans : verre clair", "aus: klares Glas", "sem: vidro claro", "без него: прозрачное стекло"},
    {"Thrusters", "Propulsores", "Propulseurs", "Düsen", "Propulsores", "Двигатели"},
    {"the jetpack nozzles", "las toberas del jetpack", "les tuyères du jetpack", "die Jetpack-Düsen", "os bocais do jetpack", "сопла джетпака"},
    {"Chest gear", "Equipo del pecho", "Équipement de poitrine", "Brustausrüstung", "Equipamento do peito", "Нагрудное снаряжение"},
    {"display, dials, lights, hoses", "pantalla, diales, luces, tubos", "écran, cadrans, voyants, tuyaux", "Display, Regler, Lichter, Schläuche", "tela, mostradores, luzes, mangueiras", "экран, ручки, огни, шланги"},
    {"Shoulder pads", "Hombreras", "Épaulettes", "Schulterpolster", "Ombreiras", "Наплечники"},
    {"Antenna", "Antena", "Antenne", "Antenne", "Antena", "Антенна"},
    {"Helmet lamps", "Luces del casco", "Lampes du casque", "Helmlampen", "Luzes do capacete", "Фонари шлема"},
    {"lamps and camera", "luces y cámara", "lampes et caméra", "Lampen und Kamera", "luzes e câmera", "фонари и камера"},
    {"Trim", "Adornos", "Garnitures", "Zierleisten", "Detalhes", "Отделка"},
    {"straps, rings and bands", "correas, anillos y bandas", "sangles, anneaux et bandes", "Riemen, Ringe und Bänder", "alças, anéis e faixas", "ремни, кольца и полосы"},
    {"Badges", "Insignias", "Insignes", "Abzeichen", "Insígnias", "Значки"},
    {"mission patch and buckle", "parche de misión y hebilla", "écusson de mission et boucle", "Missionsabzeichen und Schnalle", "emblema da missão e fivela", "нашивка миссии и пряжка"},
    {"Design pieces", "Piezas de diseño", "Pièces de design", "Designteile", "Peças de design", "Детали дизайна"},
    {"a design suit's armour, fin, pack or cape", "armadura, aleta, mochila o capa de un traje de diseño", "armure, aileron, sac ou cape d'une combinaison design", "Rüstung, Finne, Pack oder Umhang eines Designanzugs", "armadura, barbatana, mochila ou capa de um traje de design", "броня, плавник, ранец или плащ"},
    {"Canyon Racer", "Corredor del cañón", "Coureur du canyon", "Canyon-Racer", "Corredor do cânion", "Гонщик каньона"},
    {"Valles Scout", "Explorador Valles", "Éclaireur Valles", "Valles-Späher", "Batedor Valles", "Разведчик Валлес"},
    {"Ares Trooper", "Soldado Ares", "Soldat Arès", "Ares-Soldat", "Soldado Ares", "Боец Ареса"},
    {"Crimson Guard", "Guardia carmesí", "Garde pourpre", "Purpurwache", "Guarda carmesim", "Багровая стража"},
    {"Hellas Hauler", "Cargador Hellas", "Porteur Hellas", "Hellas-Schlepper", "Carregador Hellas", "Носильщик Эллады"},
    {"Polar Heavy", "Pesado polar", "Lourd polaire", "Polar-Schwer", "Pesado polar", "Полярный тяжёлый"},
    {"Commander", "Comandante", "Commandant", "Kommandant", "Comandante", "Командир"},
    {"Void Walker", "Caminante del vacío", "Marcheur du vide", "Leerenwanderer", "Andarilho do vazio", "Странник пустоты"},
    {"often", "a menudo", "souvent", "oft", "frequentemente", "часто"},
};

const std::unordered_map<std::string_view, const Row*>& table() {
    static const std::unordered_map<std::string_view, const Row*> map = [] {
        std::unordered_map<std::string_view, const Row*> m;
        for (const Row& r : kTable) m.emplace(r[0], &r);
        return m;
    }();
    return map;
}

int fromCode(const std::string& s) {
    for (int i = 0; i < LANG_COUNT; ++i)
        if (s.size() >= 2 && s.compare(0, 2, kCodes[i]) == 0) return i;
    return -1;
}

std::string settingsFile() { return dataDir() + "/language.txt"; }

}  // namespace

const char* langName(int lang) { return lang >= 0 && lang < LANG_COUNT ? kNames[lang] : kNames[0]; }

int systemLanguage() {
#if defined(_WIN32)
    switch (GetUserDefaultUILanguage() & 0x3ff) {  // the primary language id
        case 0x0a: return LANG_ES;
        case 0x0c: return LANG_FR;
        case 0x07: return LANG_DE;
        case 0x16: return LANG_PT;
        case 0x19: return LANG_RU;
        default: return LANG_EN;
    }
#elif defined(__APPLE__)
    int found = LANG_EN;
    if (CFArrayRef langs = CFLocaleCopyPreferredLanguages()) {
        if (CFArrayGetCount(langs) > 0) {
            char buf[16] = {0};
            if (CFStringGetCString((CFStringRef)CFArrayGetValueAtIndex(langs, 0), buf, sizeof buf, kCFStringEncodingUTF8)) {
                int l = fromCode(buf);
                if (l >= 0) found = l;
            }
        }
        CFRelease(langs);
    }
    return found;
#else
    for (const char* var : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char* v = std::getenv(var);
        if (v && *v) {
            int l = fromCode(v);
            return l >= 0 ? l : LANG_EN;
        }
    }
    return LANG_EN;
#endif
}

void loadLanguage() {
    std::ifstream in(settingsFile());
    std::string code;
    if (in >> code) {
        int l = fromCode(code);
        if (l >= 0) { gLang = l; return; }
    }
    gLang = systemLanguage();
}

void saveLanguage() {
    makeDirs(dataDir());
    std::ofstream out(settingsFile(), std::ios::trunc);
    out << kCodes[gLang] << "\n";
}

const char* tr(const char* english) {
    if (gLang == LANG_EN || !english) return english;
    auto it = table().find(english);
    if (it == table().end()) return english;
    const char* t = (*it->second)[gLang];
    return t && *t ? t : english;
}

std::string trf(const char* english, std::initializer_list<std::string> args) {
    // One pass, so text inside an argument (a player's name) is never treated as a {n}.
    const std::string pattern = tr(english);
    std::string out;
    for (size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] == '{' && i + 2 < pattern.size() && pattern[i + 1] >= '0' && pattern[i + 1] <= '9' && pattern[i + 2] == '}') {
            size_t n = size_t(pattern[i + 1] - '0');
            if (n < args.size()) out += *(args.begin() + n);
            i += 2;
        } else {
            out += pattern[i];
        }
    }
    return out;
}
