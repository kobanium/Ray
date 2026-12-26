/**
 * @file src/mcts/Rating.cpp
 * @author Yuki Kobayashi
 * @~english
 * @brief Move rating for Monte-Carlo simulation.
 * @~japanese
 * @brief モンテカルロ・シミュレーション用の着手評価
 */
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iomanip>
#include <iostream>
#include <string>

#include "board/Point.hpp"
#include "common/Message.hpp"
#include "feature/Nakade.hpp"
//#include "feature/Semeai.hpp"
#include "feature/SimulationFeature.hpp"
#include "mcts/Rating.hpp"
#include "util/Utility.hpp"


/**
 * @~english
 * @brief 3x3 pattern gamma values.
 * @~japanese
 * @brief 3x3パターンのγ値
 */
static float po_pat3[PAT3_MAX];

/**
 * @~english
 * @brief MD2 pattern gamma values.
 * @~japanese
 * @brief MD2のパターンのγ値
 */
static float po_md2[MD2_MAX];

/**
 * @~english
 * @brief Pattern gamma values.
 * @~japanese
 * @brief 配石パターンのγ値の積
 */
static float po_pattern[MD2_MAX];

/**
 * @~english
 * @brief Move distance original gamma values.
 * @~japanese
 * @brief 学習した着手距離の特徴 
 */
static float po_neighbor_orig[PREVIOUS_DISTANCE_MAX];

/**
 * @~english
 * @brief Move distance gamma values.
 * @~japanese
 * @brief 補正した着手距離の特徴
 */
static float po_previous_distance[PREVIOUS_DISTANCE_MAX];

/**
 * @~english
 * @brief Neighbor intersections must be updated.
 * @~japanese
 * @brief MD2パターンが届く範囲
 */
static int neighbor[UPDATE_NUM];

/**
 * @~english
 * @brief Capture feature gamma values.
 * @~japanese
 * @brief 戦術的特徴(トリ)
 */
static float sim_capture[SIM_CAPTURE_MAX];

/**
 * @~english
 * @brief Extension feature gamma values.
 * @~japanese
 * @brief 戦術的特徴(アタリにされた石のノビ)
 */
static float sim_save_extension[SIM_SAVE_EXTENSION_MAX];

/**
 * @~english
 * @brief Atari feature gamma values.
 * @~japanese
 * @brief 戦術的特徴(アタリ)
 */
static float sim_atari[SIM_ATARI_MAX];

/**
 * @~english
 * @brief Extension feature gamma values.
 * @~japanese
 * @brief 戦術的特徴(ノビ)
 */
static float sim_extension[SIM_EXTENSION_MAX];

/**
 * @~english
 * @brief Dame feature gamma values.
 * @~japanese
 * @brief 戦術的特徴(ダメを詰める手)
 */
static float sim_dame[SIM_DAME_MAX];

/**
 * @~english
 * @brief Throw-in feature gamma values.
 * @~japanese
 * @brief 戦術的特徴(ホウリコミ)
 */
static float sim_throw_in[SIM_THROW_IN_MAX];

/**
 * @~english
 * @brief Bias value for move distance = 2, 3.
 * @~japanese
 * @brief 着手距離2, 3のγ値の補正
 */
static double neighbor_bias = NEIGHBOR_BIAS;

/**
 * @~english
 * @brief Bias value for move distance = 4.
 * @~japanese
 * @brief 着手距離4のγ値の補正
 */
static double jump_bias = JUMP_BIAS;


//  γ読み込み
static void LoadFeatureParameters( void );

// MD2パターン用のパラメータ読み込み
static void LoadMD2Parameter( const char *filename, float params[] );

// パラメータ読み込み
static void LoadParameter( const char *file, float params[], const int array_size );


/**
 * @~english
 * @brief Set nerghbor positions.
 * @~japanese
 * @brief 近傍の座標の設定
 */
void
SetNeighbor( void )
{
  neighbor[ 0] = -2 * board_size;
  neighbor[ 1] = - board_size - 1;
  neighbor[ 2] = - board_size;
  neighbor[ 3] = - board_size + 1;
  neighbor[ 4] = -2;
  neighbor[ 5] = -1;
  neighbor[ 6] = 0;
  neighbor[ 7] = 1;
  neighbor[ 8] = 2;
  neighbor[ 9] = board_size - 1;
  neighbor[10] = board_size;
  neighbor[11] = board_size + 1;
  neighbor[12] = 2 * board_size;

  SetCrossPosition();
}


/**
 * @~english
 * @brief Initialization.
 * @~japanese
 * @brief 初期化
 */
void
InitializeRating( void )
{
  // γ読み込み
  LoadFeatureParameters();
}


/**
 * @~english
 * @brief Calculate gamma value of tactical features.
 * @param[in] features Tactical features indice.
 * @return Gamma value of tactical features.
 * @~japanese
 * @brief 戦術的特徴のスコアの計算
 * @param[in] features 戦術的特徴のインデックス
 * @return 戦術的特徴のγ値
 */
inline double
CalculateTacticalFeatures( unsigned char *features )
{
  double rate =
    sim_capture[features[CAPTURE]] *
    sim_save_extension[features[SAVE_EXTENSION]] *
    sim_atari[features[ATARI]] *
    sim_extension[features[EXTENSION]] *
    sim_dame[features[DAME]] *
    sim_throw_in[features[THROW_IN]];

  return rate;
}


/**
 * @~english
 * @brief Generate next move using rating.
 * @param[in] game Board position data.
 * @param[in] color Player color.
 * @param[in] mt Random number generator.
 * @return Next move.
 * @~japanese
 * @brief 次の着手の生成
 * @param[in] game 局面データ
 * @param[in] color 手番の色
 * @param[in] mt 乱数生成器
 * @return 次の着手
 */
int
RatingMove( game_info_t *game, int color, std::mt19937_64 &mt )
{
  long long *rate = game->rate[color - 1];
  long long *sum_rate_row = game->sum_rate_row[color - 1];
  long long *sum_rate = &game->sum_rate[color - 1];
  int y, pos;
  long long rand_num;

  // レートの部分更新
  PartialRating(game, color, sum_rate, sum_rate_row, rate);

  // 合法手を選択するまでループ
  while (true) {
    if (*sum_rate == 0) {
      pos = PASS;
      break;
    }

    rand_num = (mt() % (*sum_rate)) + 1;

    // 縦方向の位置を求める
    y = board_start;
    while (rand_num > sum_rate_row[y]){
      rand_num -= sum_rate_row[y++];
    }

    // 横方向の位置を求める
    pos = POS(board_start, y);
    do {
      rand_num -= rate[pos];
      if (rand_num <= 0) break;
      pos++;
    } while (true);

    // 選ばれた手が合法手ならループを抜け出し
    // そうでなければその箇所のレートを0にし, 手を選びなおす
    if (IsLegalNotEye(game, pos, color)) {
      break;
    } else {
      *sum_rate -= rate[pos];
      sum_rate_row[y] -= rate[pos];
      rate[pos] = 0;
    }
  }

  return pos;
}


// 隅の二の一に対する斜めの応手
static bool
IsCornerReplyPoint( const int pos )
{
  return (border_dis_x[pos] == 1 && border_dis_y[pos] == 2) ||
         (border_dis_x[pos] == 2 && border_dis_y[pos] == 1);
}

// 全更新と部分更新で対象座標の選び方だけを変える。
static void
UpdateRating( game_info_t *game, const int color, long long *sum_rate,
              long long *sum_rate_row, long long *rate, const bool full )
{
  const int player = color - 1;
  const int opponent = GetOppositeColor(color) - 1;
  const int pm1 = game->record[game->moves - 1].pos;
  int *update = game->update_pos[player];
  int &count = game->update_num[player];
  int previous[PURE_BOARD_MAX];
  const int previous_count = count;
  if (!full) std::copy_n(update, count, previous);
  count = 0;

  if (full) {
    *sum_rate = 0;
    std::fill_n(sum_rate_row, BOARD_SIZE, 0);
    std::fill_n(rate, BOARD_MAX, 0);
    std::fill_n(game->tactical_features, board_max * ALL_MAX, 0);
  }

  int nakade[4], nakade_count = 0;
  if (game->ko_move > 0 && game->ko_move == game->moves - 2) {
    CheckCaptureAfterKoForSimulation(game, color, update, count);
  }
  if (pm1 != PASS) {
    CheckFeaturesForSimulation(game, color, update, count);
    CheckRemove2StonesForSimulation(game, color, update, count);
    SearchNakade(game, &nakade_count, nakade);
    // 急所が直前の着手のMD2外でも、次の同色手番で補正を解除する。
    for (int i = 0; i < nakade_count; i++) {
      if (nakade[i] != NOT_NAKADE) update[count++] = nakade[i];
    }
  }

  const int feature_count = count;
  bool visited[BOARD_MAX] = {};
  const auto refresh = [&](const int pos) {
    if (visited[pos]) return;
    visited[pos] = true;
    auto *features = &game->tactical_features[pos * ALL_MAX];
    if (!game->candidates[pos] && rate[pos] == 0) {
      ClearTacticalFeatures(features);
      return;
    }

    const auto md2 = MD2(game->pat, pos);
    const auto pat3 = md2 & 0xFFFF;
    // 欠け眼の合法性は離れた場所での連の接続や呼吸点の変化にも依存する。
    if (game->candidates[pos] && false_eye[pat3] == color) {
      update[count++] = pos;
    }
    long long value = 0;
    // 隣接空点が2つ以上なら自己アタリにならず、4つなら取り・アタリもない。
    const int empty = nb4_empty[pat3];
    if (game->candidates[pos] && IsLegalNotEye(game, pos, color) &&
        (empty >= 2 || CheckSelfAtariForSimulation(game, color, pos))) {
      if (empty != 4) {
        CheckCaptureAndAtariForSimulation(game, color, pos);
      }
      double gamma = po_pattern[md2];
      gamma *= CalculateTacticalFeatures(features);
      if (pm1 != PASS) {
        const int dis = DIS(pos, pm1);
        if (dis >= 2 && dis < 5) gamma *= po_previous_distance[dis - 2];
        if (dis == 3 && IsCornerReplyPoint(pm1) && IsCornerReplyPoint(pos)) {
          gamma *= 1000.0;
        } else if (std::find(nakade, nakade + nakade_count, pos) != nakade + nakade_count) {
          gamma *= 10000.0;
        }
      }
      value = static_cast<long long>(gamma) + 1;
    }
    ClearTacticalFeatures(features);
    const long long delta = value - rate[pos];
    *sum_rate += delta;
    sum_rate_row[board_y[pos]] += delta;
    rate[pos] = value;
  };

  if (full) {
    for (int i = 0; i < pure_board_max; i++) refresh(onboard_pos[i]);
    return;
  }

  const auto refresh_neighbors = [&](const int center) {
    for (int i = 0; i < UPDATE_NUM; i++) refresh(center + neighbor[i]);
  };
  // 直近の盤面変化と前回の距離補正を更新する。
  for (int i = 1; i <= 3 && i < game->moves; i++) {
    const int pos = game->record[game->moves - i].pos;
    if (pos != PASS) refresh_neighbors(pos);
  }
  for (int i = 0; i < previous_count; i++) refresh(previous[i]);
  for (int i = 0; i < feature_count; i++) refresh(update[i]);
  for (int i = 0; i < game->update_num[opponent]; i++) refresh(game->update_pos[opponent][i]);

  // 両色が打ち上げた石とその周辺を更新する。
  for (int side = 0; side < 2; side++) {
    const int *captures = game->capture_pos[side];
    int pos = captures[0];
    while (pos < CAPTURE_END) {
      refresh_neighbors(pos);
      pos = captures[pos];
    }
  }
}

/**
 * @~english
 * @brief Update rating value for intersections must be updated.
 * @param[in, out] game Board position data.
 * @param[in] color Player's color.
 * @param[in, out] sum_rate Total rate value.
 * @param[in, out] sum_rate_row Total rate value for each rows.
 * @param[in, out] rate Rate value for each coordinates.
 * @~japanese
 * @brief レートの部分更新
 * @param[in] game 局面情報
 * @param[in] color 手番の色
 * @param[in, out] sum_rate レートの合計値
 * @param[in, out] sum_rate_row 各行のレートの合計値
 * @param[in, out] rate 各座標のレート
 */
void
PartialRating( game_info_t *game, int color, long long *sum_rate, long long *sum_rate_row, long long *rate )
{
  UpdateRating(game, color, sum_rate, sum_rate_row, rate, false);
}


/**
 * @~english
 * @brief Update rating value for all intersections..
 * @param[in, out] game Board position data.
 * @param[in] color Player's color.
 * @param[in, out] sum_rate Total rate value.
 * @param[in, out] sum_rate_row Total rate value for each rows.
 * @param[in, out] rate Rate value for each coordinates.
 * @~japanese
 * @brief 全ての合法手のレートの計算
 * @param[in] game 局面情報
 * @param[in] color 手番の色
 * @param[in, out] sum_rate レートの合計値
 * @param[in, out] sum_rate_row 各行のレートの合計値
 * @param[in, out] rate 各座標のレート
 */
void
Rating( game_info_t *game, int color, long long *sum_rate, long long *sum_rate_row, long long *rate )
{
  UpdateRating(game, color, sum_rate, sum_rate_row, rate, true);
}


/**
 * @~english
 * @brief Read all parameters for Monte-Carlo simulation.
 * @~japanese
 * @brief モンテカルロ・シミュレーション用のパラメータ読み込み
 */
static void
LoadFeatureParameters( void )
{
  std::string po_parameters_path = GetWorkingDirectory() + PATH_SEPARATOR + "sim_params" + PATH_SEPARATOR;
  std::string path;

  // 直前の着手からの距離の読み込み
  path = po_parameters_path + "PreviousDistance.txt";
  LoadParameter(path.c_str(), po_neighbor_orig, PREVIOUS_DISTANCE_MAX);

  // 直前の着手からの距離のγを補正して出力
  for (int i = 0; i < PREVIOUS_DISTANCE_MAX - 1; i++) {
    po_previous_distance[i] = static_cast<float>(po_neighbor_orig[i] * neighbor_bias);
  }
  po_previous_distance[2] = static_cast<float>(po_neighbor_orig[2] * jump_bias);

  // 戦術的特徴の読み込み
  path = po_parameters_path + "CaptureFeature.txt";
  LoadParameter(path.c_str(), sim_capture, SIM_CAPTURE_MAX);

  path = po_parameters_path + "SaveExtensionFeature.txt";
  LoadParameter(path.c_str(), sim_save_extension, SIM_SAVE_EXTENSION_MAX);

  path = po_parameters_path + "AtariFeature.txt";
  LoadParameter(path.c_str(), sim_atari, SIM_ATARI_MAX);

  path = po_parameters_path + "ExtensionFeature.txt";
  LoadParameter(path.c_str(), sim_extension, SIM_EXTENSION_MAX);

  path = po_parameters_path + "DameFeature.txt";
  LoadParameter(path.c_str(), sim_dame, SIM_DAME_MAX);

  path = po_parameters_path + "ThrowInFeature.txt";
  LoadParameter(path.c_str(), sim_throw_in, SIM_THROW_IN_MAX);

  // 3x3のパターンの読み込み
  path = po_parameters_path + "Pat3.txt";
  LoadParameter(path.c_str(), po_pat3, PAT3_MAX);

  // マンハッタン距離2のパターンの読み込み
  path = po_parameters_path + "MD2.txt";
  LoadMD2Parameter(path.c_str(), po_md2);

  // 3x3とMD2のパターンをまとめる
  for (int i = 0; i < MD2_MAX; i++){
    if (po_md2[i] > 0.0) {
      po_pattern[i] = static_cast<float>(po_md2[i] * 10.0);
    } else {
      po_pattern[i] = static_cast<float>(po_pat3[(i & 0xffff)] * 10.0);
    }
  }
}


/**
 * @~english
 * @brief Read parameters.
 * @param[in] filename Parameter file name.
 * @param[out] params Parameters.
 * @param[in] array_size The number of parameters.
 * @~japanese
 * @brief パラメータ読み込み
 * @param[in] filename パラメータファイル名
 * @param[out] params 読み込んだパラメータ
 * @param[in] array_size 読み込むパラメータ数
 */
static void
LoadParameter( const char *filename, float params[], const int array_size )
{
  FILE *fp;
#if defined (_WIN32)
  errno_t err;

  err = fopen_s(&fp, filename, "r");
  if (err != 0) {
    std::cerr << "can not open -" << filename << "-" << std::endl;
    exit(1);
  }
  for (int i = 0; i < array_size; i++) {
    if (fscanf_s(fp, "%e", &params[i]) == EOF) {
      std::cerr << "Read Error : " << filename << std::endl;
    }
  }
#else
  fp = fopen(filename, "r");
  if (fp == NULL) {
    std::cerr << "can not open -" << filename << "-" << std::endl;
    exit(1);
  }
  for (int i = 0; i < array_size; i++) {
    if (fscanf(fp, "%e", &params[i]) == EOF) {
      std::cerr << "Read Error : " << filename << std::endl;
      exit(1);
    }
  }
#endif
  fclose(fp);
}


/**
 * @~english
 * @brief Read parameters for MD2 pattern.
 * @param[in] filename Parameter file name.
 * @param[out] params MD2 pattern's parameters.
 * @~japanese
 * @brief MD2パターン用のパラメータ読み込み
 * @param[in] filename パラメータファイル名
 * @param[out] params 読み込んだパラメータ
 */
static void
LoadMD2Parameter( const char *filename, float params[] )
{
  FILE *fp;
  int index;
  float rate;
  unsigned int transp[16];

  for (int i = 0; i < MD2_MAX; i++) {
    params[i] = -1.0;
  }
#if defined (_WIN32)
  errno_t err;

  err = fopen_s(&fp, filename, "r");
  if (err != 0) {
    std::cerr << "can not open -" << filename << "-" << std::endl;
    exit(1);
  }
  while (fscanf_s(fp, "%d%e", &index, &rate) != EOF) {
    MD2Transpose16(static_cast<unsigned int>(index), transp);
    for (int i = 0; i < 16; i++) {
      params[transp[i]] = rate;
    }
  }
#else
  fp = fopen(filename, "r");
  if (fp == NULL) {
    std::cerr << "can not open -" << filename << "-" << std::endl;
    exit(1);
  }
  while (fscanf(fp, "%d%e", &index, &rate) != EOF) {
    MD2Transpose16(static_cast<unsigned int>(index), transp);
    for (int i = 0; i < 16; i++) {
      params[transp[i]] = rate;
    }
  }
#endif
  fclose(fp);
}


/**
 * @~english
 * @brief Calculate all move's rating value.
 * @param[in] game Board position data.
 * @param[in] color Player's color.
 * @param[out] rate Rating value for all intersections.
 * @~japanese
 * @brief 各着手のレート値の計算
 * @param[in] game 局面情報
 * @param[in] color 手番の色
 * @param[out] rate 各交点のレート値
 */
void
AnalyzePoRating( game_info_t *game, int color, double rate[] )
{
  const int moves = game->moves;
  const int pm1 = game->record[moves - 1].pos;
  double gamma;
  int update_pos[BOARD_MAX], update_num = 0;  
  
  for (int i = 0; i < pure_board_max; i++) {
    const int pos = onboard_pos[i];
    ClearTacticalFeatures(&game->tactical_features[pos * ALL_MAX]);
  }
  
  CheckFeaturesForSimulation(game, color, update_pos, update_num);
  CheckRemove2StonesForSimulation(game, color, update_pos, update_num);
  if (game->ko_move == moves - 2) {
    CheckCaptureAfterKoForSimulation(game, color, update_pos, update_num);
  }
  
  for (int i = 0; i < pure_board_max; i++) {
    const int pos = onboard_pos[i];
    
    if (!IsLegal(game, pos, color)) {
      rate[i] = 0.0;
      continue;
    }
    
    CheckSelfAtariForSimulation(game, color, pos);
    CheckCaptureAndAtariForSimulation(game, color, pos);
    
    gamma = 1.0;
    
    if (pm1 != PASS) {
      const int distance = DIS(pos, pm1);
      if (distance == 2) {
        gamma *= po_neighbor_orig[0];
      } else if (distance == 3) {
        gamma *= po_neighbor_orig[1];
      } else if (distance == 4) {
        gamma *= po_neighbor_orig[2];
      }
    }
    
    gamma *= CalculateTacticalFeatures(&game->tactical_features[pos * ALL_MAX]);
    gamma *= po_pattern[MD2(game->pat, pos)];
    rate[i] = gamma;
  }
}
