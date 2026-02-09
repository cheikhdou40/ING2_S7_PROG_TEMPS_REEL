/*
 * TP4 - Ex 4.6 : Gestion de Parking (Version B)
 * Carte : Arduino Uno R4 WiFi
 *DIENG_MOUFTAOU
 */

#include <Arduino_FreeRTOS.h>
#include <Servo.h>

// --- Définition des broches ---
const int PIN_BTN_ENTREE = 2; // Bouton d'entrée (Attention au câblage !)
const int PIN_BTN_SORTIE = 3; // Bouton de sortie
const int PIN_MOTEUR     = 9; // Servo barrière

// --- Types et Structures pour la Queue ---
// Enumération pour distinguer les actions (RAZ ou Sortie)
typedef enum {
  TYPE_RAZ,      // Remise à zéro
  TYPE_SORTIE    // Véhicule qui part
} TypeEvenement;

// Structure du message envoyé à la tâche principale
typedef struct {
  TypeEvenement type;
} MessageEvenement;

// --- Variables Globales ---
QueueHandle_t fileNombreVehicules; // Queue vers l'affichage
QueueHandle_t fileCommandes;       // Queue des événements (reset/sortie)
Servo monServo;

// --- Prototypes ---
void TachePrincipale(void *pvParameters);
void TacheAffichage(void *pvParameters);
void TacheSerieRAZ(void *pvParameters);
void TacheGestionSortie(void *pvParameters);

void setup() {
  Serial.begin(9600);

  // Configuration des entrées/sorties
  pinMode(PIN_BTN_ENTREE, INPUT_PULLUP);
  pinMode(PIN_BTN_SORTIE, INPUT_PULLUP);
  
  // Initialisation du servomoteur
  monServo.attach(PIN_MOTEUR);
  monServo.write(0); // On s'assure que c'est fermé

  // Création des Files d'attente (Queues)
  // Une file de taille 1 pour la donnée "nombre de voitures"
  fileNombreVehicules = xQueueCreate(1, sizeof(uint32_t));
  
  // Une file de taille 5 pour stocker les demandes (reset ou sortie)
  fileCommandes = xQueueCreate(5, sizeof(MessageEvenement));

  // Vérification que les queues sont bien créées
  if (fileNombreVehicules != NULL && fileCommandes != NULL) {
    
    // Création des 4 tâches demandées dans le sujet
    
    // Tâche 1 : Gestion globale (Priorité Moyenne)
    xTaskCreate(TachePrincipale, "MainTask", 128, NULL, 2, NULL);

    // Tâche 2 : Affichage console (Priorité Basse)
    xTaskCreate(TacheAffichage, "Display", 128, NULL, 1, NULL);

    // Tâche 3 : Écoute du port série pour le Reset (Priorité Basse)
    xTaskCreate(TacheSerieRAZ, "SerialListen", 128, NULL, 1, NULL);

    // Tâche 4 : Détection de sortie (Priorité Moyenne)
    xTaskCreate(TacheGestionSortie, "ExitDetect", 128, NULL, 2, NULL);

    // Lancement de l'OS
    vTaskStartScheduler();
  } else {
    Serial.println("Erreur : Impossible de créer les Queues.");
  }
}

void loop() {
  // Vide car géré par FreeRTOS
}

// -------------------------------------------------------------
// TÂCHE 1 : Cœur du système (Entrée, Servo, Compteur)
// -------------------------------------------------------------
void TachePrincipale(void *pvParameters) {
  uint32_t compteur = 0;
  uint8_t etatPrecedentBtn = HIGH;
  MessageEvenement msgRecu;

  // Initialisation de la queue d'affichage
  xQueueOverwrite(fileNombreVehicules, &compteur);

  for (;;) {
    // 1. Gestion de l'ENTRÉE (Bouton + Barrière)
    int etatBtn = digitalRead(PIN_BTN_ENTREE);
    
    // Détection appui (front descendant)
    if (etatPrecedentBtn == HIGH && etatBtn == LOW) {
      compteur++; // Une voiture de plus
      
      // Mise à jour vers la tâche d'affichage
      xQueueOverwrite(fileNombreVehicules, &compteur);
      
      // Animation Barrière
      Serial.println(F("[ACTION] Ouverture Barriere (5s)"));
      monServo.write(90); // Ouvre
      vTaskDelay(pdMS_TO_TICKS(5000)); // Attend 5 secondes
      monServo.write(0);  // Ferme
      Serial.println(F("[ACTION] Fermeture Barriere"));
    }
    etatPrecedentBtn = etatBtn;

    // 2. Traitement des commandes venant des autres tâches (Reset / Sortie)
    // On vérifie s'il y a un message dans la file (attente max 10 ticks)
    if (xQueueReceive(fileCommandes, &msgRecu, 10) == pdPASS) {
      
      if (msgRecu.type == TYPE_RAZ) {
        // Commande de RESET reçue
        compteur = 0;
        Serial.println(F("[CMD] Compteur remis a zero."));
      } 
      else if (msgRecu.type == TYPE_SORTIE) {
        // Commande de SORTIE reçue
        if (compteur > 0) {
          compteur--;
          Serial.println(F("[CMD] Une voiture quitte le parking."));
        }
      }
      
      // On met à jour l'affichage après modification
      xQueueOverwrite(fileNombreVehicules, &compteur);
    }
    
    // Petite pause pour la stabilité
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

// -------------------------------------------------------------
// TÂCHE 2 : Affichage des données
// -------------------------------------------------------------
void TacheAffichage(void *pvParameters) {
  uint32_t nbVoitures;
  
  for (;;) {
    // Attend qu'une nouvelle valeur arrive dans la queue (Wait Infini)
    if (xQueueReceive(fileNombreVehicules, &nbVoitures, portMAX_DELAY) == pdPASS) {
      Serial.print("--- Status : ");
      Serial.print(nbVoitures);
      Serial.println(" voitures presentes ---");
    }
  }
}

// -------------------------------------------------------------
// TÂCHE 3 : Reset par commande Série
// -------------------------------------------------------------
void TacheSerieRAZ(void *pvParameters) {
  MessageEvenement msg;
  msg.type = TYPE_RAZ;

  for (;;) {
    if (Serial.available() > 0) {
      char c = Serial.read();
      // Si on reçoit 'R' ou 'r', on envoie l'ordre de reset
      if (c == 'R' || c == 'r') {
        xQueueSendToBack(fileCommandes, &msg, portMAX_DELAY);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(100)); // Vérification périodique
  }
}

// -------------------------------------------------------------
// TÂCHE 4 : Gestion du bouton de Sortie
// -------------------------------------------------------------
void TacheGestionSortie(void *pvParameters) {
  MessageEvenement msg;
  msg.type = TYPE_SORTIE;
  uint8_t lastState = HIGH;

  for (;;) {
    int currentState = digitalRead(PIN_BTN_SORTIE);
    
    // Détection d'appui sur le bouton sortie
    if (lastState == HIGH && currentState == LOW) {
      // Envoi de l'événement à la Tâche 1 via la Queue
      xQueueSendToBack(fileCommandes, &msg, portMAX_DELAY);
      vTaskDelay(pdMS_TO_TICKS(250)); // Anti-rebond bouton
    }
    
    lastState = currentState;
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}